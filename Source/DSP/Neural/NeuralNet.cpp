#include "DSP/Neural/NeuralNet.h"

#include <algorithm>
#include <cmath>

namespace zygote::dsp
{
using namespace neural;

namespace
{
    /** Rises over length - fall samples (sin^2) and falls over the last `fall` (cos^2). */
    std::vector<float> slowFastWindow (int length, int fall)
    {
        std::vector<float> w ((std::size_t) length);
        const int rise = length - fall;
        for (int n = 0; n < length; ++n)
        {
            const double a = n < rise ? std::sin (0.5 * kPi * (n + 0.5) / rise) : std::cos (0.5 * kPi * (n - rise + 0.5) / fall);
            w[(std::size_t) n] = (float) (a * a);
        }
        return w;
    }

    double energyOf (const std::vector<float>& w)
    {
        double s = 0.0;
        for (float v : w)
            s += (double) v * v;
        return s;
    }

    /** Hops from the centre of the energy of a window to its end. */
    double centreOf (const std::vector<float>& w, int hop)
    {
        double s = 0.0, t = 0.0;
        for (std::size_t n = 0; n < w.size(); ++n)
        {
            const double e = (double) w[n] * w[n];
            s += e;
            t += e * ((double) n + 0.5);
        }
        return ((double) w.size() - t / s) / hop;
    }

    /** Share of the energy of a window that lies in its newest k hops. */
    std::vector<float> tailOf (const std::vector<float>& w, int hop)
    {
        const double all = energyOf (w);
        std::vector<float> t { 0.0f };
        double s = 0.0;
        for (int at = (int) w.size(); at > 0; at -= hop)
        {
            for (int i = at - hop; i < at; ++i)
                s += (double) w[(std::size_t) i] * w[(std::size_t) i];
            t.push_back ((float) (s / all));
        }
        return t;
    }

    inline float sumOf (__m128 a) noexcept
    {
        a = _mm_add_ps (a, _mm_movehl_ps (a, a));
        return _mm_cvtss_f32 (_mm_add_ss (a, _mm_shuffle_ps (a, a, 1)));
    }

    /** Trackers that fall faster than they rise are floors: they get back what a fade took from them. */
    inline void restore (float* h, float v, const float* kappa, int n, const FloorMemory& memory, std::size_t at) noexcept
    {
        for (int k = 0; k < n; ++k)
            if (kappa[k] < 0.0f)
                h[k] = std::max (h[k], memory.least (at + (std::size_t) k, v));
    }

    /** One step of the ballistic cells of a level (decibels): h += sigmoid (rate + kappa limited (v - h)) (v - h), but at least `share` (v - h).
        n: a multiple of 4. */
    inline void follow (float* h, float v, const float* rate, const float* kappa, int n, bool start, float share) noexcept
    {
        const __m128 least = _mm_set1_ps (share);
        const __m128 in = _mm_set1_ps (v), reach = _mm_set1_ps (kReach), back = _mm_set1_ps (-kReach);
        for (int k = 0; k < n; k += 4)
        {
            __m128 s = start ? in : _mm_loadu_ps (h + k);
            const __m128 e = _mm_sub_ps (in, s);
            const __m128 z = _mm_max_ps (least, logistic4 (_mm_add_ps (_mm_loadu_ps (rate + k), _mm_mul_ps (_mm_loadu_ps (kappa + k), _mm_max_ps (back, _mm_min_ps (reach, e))))));
            _mm_storeu_ps (h + k, _mm_add_ps (s, _mm_mul_ps (z, e)));
        }
    }
} // namespace

std::array<double, kBands> BandShares::centres()
{
    const auto build = [] (double q)
    {
        std::array<double, kBands> v {};
        v[0] = 50.0;
        for (std::size_t i = 1; i < v.size(); ++i)
            v[i] = v[i - 1] + std::max (58.6, q * 24.7 * (1.0 + 0.00437 * v[i - 1]));
        return v;
    };
    double lo = 0.2, hi = 4.0;
    for (int i = 0; i < 60; ++i)
    {
        const double q = 0.5 * (lo + hi);
        (build (q).back() < 20000.0 ? lo : hi) = q;
    }
    return build (0.5 * (lo + hi));
}

void BandShares::prepare (int size, double fs)
{
    const auto c = centres();
    band.resize ((std::size_t) (size / 2 + 1));
    up.resize (band.size());
    for (int k = 0; k <= size / 2; ++k)
    {
        const double f = k * fs / size;
        const int b = std::clamp ((int) (std::upper_bound (c.begin(), c.end(), f) - c.begin()) - 1, 0, kBands - 2);
        band[(std::size_t) k] = b;
        up[(std::size_t) k] = (float) std::clamp ((f - c[(std::size_t) b]) / (c[(std::size_t) b + 1] - c[(std::size_t) b]), 0.0, 1.0);
    }
}

void NeuralNet::prepare (std::shared_ptr<const NeuralModel> m, double sampleRate)
{
    fs = sampleRate;
    R = factorFor (fs);
    model = std::move (m);
    const int N = kLong * R, S = kShort * R, hopSize = kHop * R;
    longFft.prepare (N);
    shortFft.prepare (S);
    pitchFft.prepare (2 * N);
    longShares.prepare (N, fs);
    shortShares.prepare (S, fs);
    longWindow = slowFastWindow (N, kFall * R);
    shortWindow = slowFastWindow (S, kFall * R);
    longTail = tailOf (longWindow, hopSize);
    shortTail = tailOf (shortWindow, hopSize);
    longPower = (float) (2.0 / (N * energyOf (longWindow)));
    shortPower = (float) (2.0 / (S * energyOf (shortWindow)));
    work.assign ((std::size_t) (2 * N), 0.0f);
    re.assign ((std::size_t) (N / 2 + 1), 0.0f);
    im = power = re;
    pitchRe.assign ((std::size_t) (N + 1), 0.0f);
    pitchIm = pitchRe;
    correlation.assign ((std::size_t) (2 * N), 0.0f);

    // The filter of a hop is reached at the end of the hop, so the frame that tells about it is the one whose power window is centred there.
    const auto c = BandShares::centres();
    const double longCentre = centreOf (longWindow, hopSize), shortCentre = centreOf (shortWindow, hopSize);
    late.assign ((std::size_t) (kBands * kLiveHeads), 0);
    nearFirst.assign (kBands, 0);
    for (int b = 0; b < kBands; ++b)
    {
        const auto i = (std::size_t) b;
        const double width = b == 0 ? c[1] - c[0] : b == kBands - 1 ? c[i] - c[i - 1] : 0.5 * (c[i + 1] - c[i - 1]);
        const double q = std::clamp ((width - 160.0) / 150.0, 0.0, 1.0);
        quickShare[i] = (float) q;
        quickLong[i] = (float) (1.0 - q);
        for (int o = 0; o < kLiveHeads; ++o)
            late[(std::size_t) (b * kLiveHeads + o)] = std::max (0, kLiveHops[o] - 1 - (int) std::lround (longCentre * (1.0 - q) + shortCentre * q));
        nearFirst[i] = (int) std::lround (c[i] / (fs / N)) - 1 - kNear / 2;
    }
    lagEdge.clear();
    for (int i = 0; i <= kLags; ++i)
    {
        // whole samples at 48 kHz, as in training, and the same periods at any other rate
        int e = (int) std::lround (std::lround (kLagLow * std::pow ((double) kLagHigh / kLagLow, (double) i / kLags)) * fs / 48000.0);
        if (i > 0)
            e = std::max (e, lagEdge.back() + 1);
        lagEdge.push_back (e);
    }

    if (model != nullptr)
    {
        C = model->channels;
        const auto n = (std::size_t) (kTokens * C);
        x.assign (n, 0.0f);
        y = trunkTokens = deepest = x;
        loudness.assign ((std::size_t) C, 0.0f);
        gv.assign ((std::size_t) (2 * C), 0.0f);
        cell.assign (n * model->blocks.size(), 0.0f);
        hidden.assign ((std::size_t) (model->across * C), 0.0f);
        inner.assign ((std::size_t) model->inner, 0.0f);
        side.assign ((std::size_t) (kLines + kLags + kTracks + 1), 0.0f);
        sideHidden.assign (64, 0.0f);
        wide.assign ((std::size_t) (kWide * C), 0.0f);
        tracks.assign ((std::size_t) ((kBands + 1) * kTracks), 0.0f);
        steered.assign ((std::size_t) (std::max (1, model->depth - 1) * kBands * kSteered), 0.0f);
        trackFloors.prepare (tracks.size(), fs / (2.0 * hopSize));
        steeredFloors.prepare (steered.size(), fs / (2.0 * hopSize));
        every = std::max (1, (2 * kHop - 16) / (kPhases * kParts * model->depth)) * R; // all slices within a step, with a little to spare
        refs.assign ((std::size_t) (kBands * model->references), 0.0f);
        for (auto& o : out)
            o.assign ((std::size_t) (kBands * model->live.width), 0.0f);
    }
    gates.assign ((std::size_t) (kLiveHeads * kBands), 0.0f);
    reset();
}

void NeuralNet::reset() noexcept
{
    begun = trunkBegun = settled = gatesBegun = deepBegun = pending = done = false;
    newest = latest = inUse = heard = 0;
    trackFloors.reset();
    steeredFloors.reset();
    std::fill (gates.begin(), gates.end(), 0.0f);
    presence = {};
}

void NeuralNet::hop (const float* sound, int filled, bool trunk, bool deep, bool spread) noexcept
{
    if (model == nullptr)
        return;
    const int N = kLong * R, S = kShort * R, hopSize = kHop * R, top = 512; // the network was trained up to 24 kHz: 512 lines at any factor
    if (filled < heard && settled) // there was a digital silence in between
    {
        trackFloors.wake();
        steeredFloors.wake();
    }
    heard = filled;
    const auto part = [&] (const std::vector<float>& tail) { return 1.0f / std::max (1.0e-3f, tail[(std::size_t) std::clamp (filled / hopSize, 1, (int) tail.size() - 1)]); };
    const float gainLong = longPower * part (longTail), gainShort = shortPower * part (shortTail);

    for (int i = 0; i < N; i += 4)
        _mm_storeu_ps (work.data() + i, _mm_mul_ps (_mm_loadu_ps (sound + i), _mm_loadu_ps (longWindow.data() + i)));
    longFft.forward (work.data(), re.data(), im.data());
    if (trunk)
    {
        std::fill (work.begin() + N, work.end(), 0.0f);
        pitchFft.forward (work.data(), pitchRe.data(), pitchIm.data());
    }
    for (int k = 0; k <= N / 2; ++k)
        power[(std::size_t) k] = k <= top ? re[(std::size_t) k] * re[(std::size_t) k] + im[(std::size_t) k] * im[(std::size_t) k] : 0.0f;
    float bands[kBands] {}, fast[kBands] {};
    for (int k = 1; k <= std::min (top, N / 2); ++k)
    {
        const int b = longShares.band[(std::size_t) k];
        const float p = power[(std::size_t) k] * gainLong, u = p * longShares.up[(std::size_t) k];
        bands[b] += p - u;
        bands[b + 1] += u;
    }
    for (int i = 0; i < S; i += 4)
        _mm_storeu_ps (work.data() + i, _mm_mul_ps (_mm_loadu_ps (sound + N - S + i), _mm_loadu_ps (shortWindow.data() + i)));
    // (the arrays of the long transform are free now: only its powers are used below)
    shortFft.forward (work.data(), re.data(), im.data());
    for (int k = 1; k <= std::min (top / 4, S / 2); ++k)
    {
        const int b = shortShares.band[(std::size_t) k];
        const float p = (re[(std::size_t) k] * re[(std::size_t) k] + im[(std::size_t) k] * im[(std::size_t) k]) * gainShort, u = p * shortShares.up[(std::size_t) k];
        fast[b] += p - u;
        fast[b + 1] += u;
    }
    newest = begun ? (newest + 1) % (int) quick.size() : 0;
    auto& now = quick[(std::size_t) newest];
    for (std::size_t b = 0; b < kBands; b += 4)
    {
        const __m128 p = _mm_add_ps (_mm_mul_ps (_mm_loadu_ps (bands + b), _mm_loadu_ps (quickLong.data() + b)), _mm_mul_ps (_mm_loadu_ps (fast + b), _mm_loadu_ps (quickShare.data() + b)));
        _mm_storeu_ps (now.data() + b, db4 (p));
    }
    if (! begun)
        for (auto& q : quick)
            q = now;
    begun = true;

    if (trunk)
    {
        if (pending) // the step before is due now
        {
            while (! done)
                done = slice();
            finishStep();
            pending = false;
        }
        float sum = 0.0f;
        for (std::size_t b = 0; b < kBands; b += 4)
        {
            const __m128 p = _mm_loadu_ps (bands + b);
            _mm_storeu_ps (level.data() + b, db4 (p));
        }
        for (float p : bands)
            sum += p;
        const float before = total;
        total = db1 (sum);
        side[(std::size_t) (kLines + kLags + kTracks)] = settled ? soft1 (total - before) : 0.0f;

        // detail of the lowest lines: decibels over the mean of the neighbours
        alignas (16) float d[kLines + 2 * kSmooth + 8];
        for (int k = 0; k < kLines + kSmooth; k += 4)
            _mm_storeu_ps (d + kSmooth + k, db4 (_mm_mul_ps (_mm_loadu_ps (power.data() + 1 + k), _mm_set1_ps (gainLong))));
        std::fill (d, d + kSmooth, d[kSmooth]);
        double run = 0.0;
        for (int k = 0; k < 2 * kSmooth; ++k)
            run += d[k];
        for (int k = 0; k < kLines; ++k)
        {
            run += d[k + 2 * kSmooth];
            side[(std::size_t) k] = d[k + kSmooth] - (float) (run / (2 * kSmooth + 1));
            run -= d[k];
        }
        for (std::size_t k = 0; k < kLines; k += 4)
            _mm_storeu_ps (side.data() + k, soft4 (_mm_loadu_ps (side.data() + k)));

        // correlation of the compressed spectrum: the pitch
        const __m128 third = _mm_set1_ps (1.0f / 3.0f), least = _mm_set1_ps (1.0e-15f / longPower);
        const int last = std::min (2 * top, N);                             // the number of the highest line the network was trained with
        for (int k = 0; k + 4 <= last; k += 4)
        {
            const __m128 a = _mm_loadu_ps (pitchRe.data() + k), b = _mm_loadu_ps (pitchIm.data() + k);
            _mm_storeu_ps (pitchRe.data() + k, exp4 (_mm_mul_ps (third, log4 (_mm_add_ps (_mm_add_ps (_mm_mul_ps (a, a), _mm_mul_ps (b, b)), least)))));
        }
        const float a = pitchRe[(std::size_t) last], b = pitchIm[(std::size_t) last];
        pitchRe[(std::size_t) last] = exp1 (first (_mm_mul_ps (third, log4 (_mm_set1_ps (a * a + b * b + 1.0e-15f / longPower)))));
        std::fill (pitchRe.begin() + last + 1, pitchRe.end(), 0.0f);
        std::fill (pitchIm.begin(), pitchIm.end(), 0.0f);
        pitchFft.inverse (pitchRe.data(), pitchIm.data(), correlation.data());
        const float scale = 1.0f / std::max (1.0e-20f, correlation[0]);
        for (int i = 0; i < kLags; ++i)
            side[(std::size_t) (kLines + i)] = scale * *std::max_element (correlation.begin() + lagEdge[(std::size_t) i], correlation.begin() + lagEdge[(std::size_t) i + 1]);
        fresh = ! settled;
        age = fresh ? 0 : std::min (age + 1, kYoung);
        share = age > 0 && age < kYoung ? 1.0f / (float) (age + 1) : 0.0f;
        beginStep();
        pending = spread && ! deep && ! fresh && model->late != 0;
        done = false;
        if (! pending)
        {
            while (! slice()) {}
            finishStep();
            if (deep)
                deepStep();
        }
        inUse = model->late != 0 && ! fresh && ! pending ? 1 - latest : latest; // (while a step is under way the newest one is the one before)
        settled = settled || filled >= N;
    }
    if (! trunkBegun)
        return;

    // the gates of LIVE: threshold, slope and release from the trunk, the level of this very hop
    const int r = model->references, w = model->live.width, n = (int) quick.size();
    const auto& head = out[(std::size_t) inUse];
    const auto& middle = reference[(std::size_t) inUse];
    for (int o = 0; o < kLiveHeads; ++o)
        for (int b = 0; b < kBands; ++b)
        {
            const float* h = head.data() + (std::size_t) (b * w + r);
            const int back = late[(std::size_t) (b * kLiveHeads + o)];
            const float v = h[o] + h[kLiveHeads + o] * (quick[(std::size_t) ((newest + n - back) % n)][(std::size_t) b] - middle[(std::size_t) b]);
            float& s = gates[(std::size_t) (o * kBands + b)];
            if (! gatesBegun)
                s = v;
            const float e = v - s;
            s += logistic1 (h[2 * kLiveHeads + o] + model->fall[(std::size_t) (b * kLiveHeads + o)] * std::clamp (e, kFallLow, kFallHigh)) * e;
        }
    gatesBegun = settled;
}

void NeuralNet::turn (std::size_t between) noexcept
{
    if (model->volume.empty())
        return;
    auto& w = loudness;
    model->volume[between].apply (y.data() + (std::size_t) (kBands * C), w.data());
    const __m128 two = _mm_set1_ps (2.0f);
    for (int c = 0; c < C; c += 4)
        _mm_storeu_ps (w.data() + c, _mm_mul_ps (two, logistic4 (_mm_loadu_ps (w.data() + c))));
    const float *scale = model->scale[between].data(), *shift = model->shift[between].data();
    for (int b = 0; b < kBands; ++b)
        for (int c = 0; c < C; c += 4)
        {
            const auto at = (std::size_t) (b * C + c);
            _mm_storeu_ps (x.data() + at, _mm_add_ps (_mm_mul_ps (_mm_loadu_ps (x.data() + at), _mm_mul_ps (_mm_loadu_ps (w.data() + c), _mm_loadu_ps (scale + at))), _mm_loadu_ps (shift + at)));
        }
}

void NeuralNet::unitTokens() noexcept
{
    for (int t = 0; t < kTokens; ++t)
    {
        const float* a = x.data() + (std::size_t) (t * C);
        float* b = y.data() + (std::size_t) (t * C);
        __m128 s = _mm_setzero_ps();
        for (int c = 0; c < C; c += 4)
        {
            const __m128 v = _mm_loadu_ps (a + c);
            s = _mm_add_ps (s, _mm_mul_ps (v, v));
        }
        const __m128 g = _mm_set1_ps (1.0f / std::sqrt (sumOf (s) / (float) C + 1.0e-4f));
        for (int c = 0; c < C; c += 4)
            _mm_storeu_ps (b + c, _mm_mul_ps (_mm_loadu_ps (a + c), g));
    }
}

/** Rows `from` to `to` of one of the four phases of a block. 0: memory; 1, 2: exchange across the bands; 3: a small network per token. */
void NeuralNet::part (const NeuralModel::Block& b, float* cells, bool start, int phase, int from, int to) noexcept
{
    const __m128 zero = _mm_setzero_ps(), quarter = _mm_set1_ps (0.25f);
    const int H = model->across;
    if (from == 0 && phase != 2)
        unitTokens();
    if (phase == 0) // time: every channel of every token is a ballistic cell
        for (int t = from; t < to; ++t)
        {
            float* memory = cells + (std::size_t) (t * C);
            b.time.apply (y.data() + (std::size_t) (t * C), gv.data());
            alignas (16) float shown[kMaxChannels];
            for (int c = 0; c < C; c += 4)
            {
                const __m128 v = _mm_loadu_ps (gv.data() + C + c);
                const __m128 h = start ? v : _mm_loadu_ps (memory + c);
                const __m128 e = _mm_sub_ps (v, h);
                const __m128 z = logistic4 (_mm_add_ps (_mm_add_ps (_mm_loadu_ps (gv.data() + c), _mm_loadu_ps (b.rate.data() + c)), _mm_mul_ps (_mm_loadu_ps (b.kappa.data() + c), e)));
                const __m128 n = _mm_add_ps (h, _mm_mul_ps (z, e));
                _mm_storeu_ps (memory + c, n);
                const __m128 open = _mm_cmpgt_ps (n, zero);
                _mm_store_ps (shown + c, _mm_or_ps (_mm_and_ps (open, n), _mm_andnot_ps (open, _mm_mul_ps (n, quarter))));
            }
            b.timeOut.add (shown, x.data() + (std::size_t) (t * C));
        }
    else if (phase == 1) // bands: the same mixture for every channel, so rows of channels are combined
        for (int h = from; h < to; ++h)
        {
            float* u = hidden.data() + (std::size_t) (h * C);
            std::fill (u, u + C, b.acrossBias[(std::size_t) h]);
            for (int c = 0; c < C; c += 32)
                combine32 (b.across.data() + (std::size_t) (h * kTokens), y.data() + c, C, kTokens, u + c);
            for (int c = 0; c < C; c += 4)
                _mm_storeu_ps (u + c, _mm_max_ps (_mm_loadu_ps (u + c), zero));
        }
    else if (phase == 2)
        for (int t = from; t < to; ++t)
            for (int c = 0; c < C; c += 32)
                combine32 (b.acrossOut.data() + (std::size_t) (t * H), hidden.data() + c, C, H, x.data() + (std::size_t) (t * C + c));
    else // tokens: the same small network for every token
        for (int t = from; t < to; ++t)
        {
            b.tokens.apply (y.data() + (std::size_t) (t * C), inner.data());
            for (int c = 0; c < model->inner; c += 4)
                _mm_storeu_ps (inner.data() + c, _mm_max_ps (_mm_loadu_ps (inner.data() + c), zero));
            b.tokensOut.add (inner.data(), x.data() + (std::size_t) (t * C));
        }
}

void NeuralNet::beginStep() noexcept
{
    const auto& m = *model;
    const bool start = fresh;
    const auto& now = quick[(std::size_t) newest];
    const auto& last = quick[(std::size_t) ((newest + (int) quick.size() - 1) % (int) quick.size())];
    // trackers of the bands and of the whole; everything after them sees differences only
    alignas (16) float in[16] {};
    for (int b = 0; b <= kBands; ++b)
    {
        const float v = b < kBands ? level[(std::size_t) b] : total;
        float* h = tracks.data() + (std::size_t) (b * kTracks);
        follow (h, v, m.trackRate.data() + (std::size_t) (b * kTracks), m.trackKappa.data() + (std::size_t) (b * kTracks), kTracks, start, share);
        if (trackFloors.active())
            restore (h, v, m.trackKappa.data() + (std::size_t) (b * kTracks), kTracks, trackFloors, (std::size_t) (b * kTracks));
        for (int k = 0; k < kTracks; k += 4)
            _mm_store_ps (in + k, soft4 (_mm_sub_ps (_mm_set1_ps (v), _mm_loadu_ps (h + k))));
        if (b == kBands)
        {
            std::copy (in, in + kTracks, side.begin() + kLines + kLags);
            break;
        }
        std::copy (h, h + kTracks, refs.begin() + b * m.references);
        in[kTracks] = soft1 (now[(std::size_t) b] - v);
        in[kTracks + 1] = soft1 (last[(std::size_t) b] - v);
        in[kTracks + 2] = soft1 (v - total);
        m.enter.apply (in, x.data() + (std::size_t) (b * C));
        if (! m.near.empty())
        {
            float lines[kNear];                                                     // the detail of the spectrum around the centre of the band
            for (int k = 0; k < kNear; ++k)
            {
                const int l = nearFirst[(std::size_t) b] + k;
                lines[k] = l >= 0 && l < kLines ? side[(std::size_t) l] : 0.0f;
            }
            for (int c = 0; c < C; c += 32)
                combine32 (lines, m.near.data() + (std::size_t) (b * kNear * C + c), C, kNear, x.data() + (std::size_t) (b * C + c));
        }
    }
    m.side1.apply (side.data(), sideHidden.data());
    for (auto& v : sideHidden)
        v = std::max (v, 0.0f);
    m.side2.apply (sideHidden.data(), x.data() + (std::size_t) (kBands * C));
    for (std::size_t i = 0; i < x.size(); i += 4)
        _mm_storeu_ps (x.data() + i, _mm_add_ps (_mm_loadu_ps (x.data() + i), _mm_loadu_ps (m.place.data() + i)));

    atBlock = atPhase = atPart = 0;
}

bool NeuralNet::slice() noexcept
{
    const auto& m = *model;
    const auto i = (std::size_t) atBlock;
    const int rows = atPhase == 1 ? m.across : kTokens, size = (rows + kParts - 1) / kParts;
    part (m.blocks[i], cell.data() + i * x.size(), fresh, atPhase, std::min (rows, atPart * size), std::min (rows, (atPart + 1) * size));
    if (++atPart < kParts)
        return false;
    atPart = 0;
    if (++atPhase < kPhases)
        return false;
    atPhase = 0;
    if (++atBlock == m.depth)
        return true;
    // between two blocks: trackers whose speed the network controls, and the volume of the channels
    unitTokens();
    for (int b = 0; b < kBands; ++b)
    {
        alignas (16) float g[8], e[8] {};
        const float v = level[(std::size_t) b];
        float* t = steered.data() + (std::size_t) (((int) i * kBands + b) * kSteered);
        m.steer[i].apply (y.data() + (std::size_t) (b * C), g);
        for (int k = 0; k < kSteered; ++k)
            g[k] += m.steerRate[i][(std::size_t) (b * kSteered + k)];
        follow (t, v, g, m.steerKappa[i].data() + (std::size_t) (b * kSteered), kSteered, fresh, share);
        if (steeredFloors.active())
            restore (t, v, m.steerKappa[i].data() + (std::size_t) (b * kSteered), kSteered, steeredFloors, (std::size_t) (((int) i * kBands + b) * kSteered));
        _mm_store_ps (e, soft4 (_mm_sub_ps (_mm_set1_ps (v), _mm_loadu_ps (t))));
        std::copy (t, t + kSteered, refs.begin() + b * m.references + kTracks + (int) i * kSteered);
        m.back[i].add (e, x.data() + (std::size_t) (b * C));
    }
    turn (i);
    return false;
}

void NeuralNet::finishStep() noexcept
{
    const auto& m = *model;
    unitTokens();
    std::copy (y.begin(), y.end(), trunkTokens.begin());

    // what the gates of LIVE are set to
    latest = 1 - latest;
    auto& head = out[(std::size_t) latest];
    const int r = m.references, w = m.live.width;
    for (int b = 0; b < kBands; ++b)
    {
        float* o = head.data() + (std::size_t) (b * w);
        m.live.apply (y.data() + (std::size_t) (b * C), o);
        const float* bias = m.liveBias.data() + (std::size_t) (b * m.live.outputs);
        for (int k = 0; k < m.live.outputs; ++k)
            o[k] += bias[k];
        const float most = *std::max_element (o, o + r);
        float sum = 0.0f, mean = 0.0f;
        for (int k = 0; k < r; ++k)
        {
            const float p = exp1 (o[k] - most);
            sum += p;
            mean += p * refs[(std::size_t) (b * r + k)];
        }
        reference[(std::size_t) latest][(std::size_t) b] = mean / sum;
        for (int k = 0; k < kLiveHeads; ++k)
            o[r + kLiveHeads + k] = 1.15f * kNeper * exp1 (std::clamp (o[r + kLiveHeads + k], -3.0f, 3.0f));
    }
    m.presence.apply (y.data() + (std::size_t) (kBands * C), presence.data());
    trackFloors.note (tracks.data());
    steeredFloors.note (steered.data());
    trunkBegun = true;
}

void NeuralNet::deepStep() noexcept
{
    const auto& m = *model;
    for (auto i = (std::size_t) m.depth; i < m.blocks.size(); ++i)
    {
        unitTokens();
        turn (i - 1);
        for (int phase = 0; phase < kPhases; ++phase)
            part (m.blocks[i], cell.data() + i * x.size(), fresh || ! deepBegun, phase, 0, phase == 1 ? m.across : kTokens);
    }
    unitTokens();
    std::copy (y.begin(), y.end(), deepest.begin());
    deepBegun = true;
}

} // namespace zygote::dsp

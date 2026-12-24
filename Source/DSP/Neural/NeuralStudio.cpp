#include "DSP/Neural/NeuralStudio.h"

namespace zygote::dsp
{
using namespace neural;

void NeuralStudio::prepare (std::shared_ptr<const NeuralModel> m, double sampleRate, int maxChannels)
{
    model = std::move (m);
    R = NeuralNet::factorFor (sampleRate);
    const double fs = NeuralNet::nominalRate (sampleRate);
    const int size = kFineSize * R, length = kFineWindow * R;
    lines = size / 2 + 1;
    fft.prepare (size);
    shares.prepare (size, fs);
    window.resize ((std::size_t) length);
    double energy = 0.0;
    for (int i = 0; i < length; ++i)
    {
        const double w = std::sin (kPi * (i + 0.5) / length);
        window[(std::size_t) i] = (float) w;
        energy += w * w;
    }
    power = (float) (2.0 / (size * energy));
    const Spectrum empty { std::vector<float> ((std::size_t) lines, 0.0f), std::vector<float> ((std::size_t) lines, 0.0f) };
    work.assign ((std::size_t) size, 0.0f);
    odds.assign ((std::size_t) lines + 4, 0.0f);
    gain = share = odds;
    exponent.assign (odds.size(), 1.0f);
    for (int k = 0; model != nullptr && k < lines; ++k)
    {
        const auto p = [this] (int b) { return model->exponent[(std::size_t) (b * (kLiveHeads + 1) + kLiveHeads)]; };
        const int b = shares.band[(std::size_t) k];
        exponent[(std::size_t) k] = p (b) + shares.up[(std::size_t) k] * (p (b + 1) - p (b));
    }
    mono.assign (kKept, empty);
    spectra.assign ((std::size_t) maxChannels, std::vector<Spectrum> (kKept, empty));
    level.assign (kKept, std::vector<float> ((std::size_t) (kFineLines + kFineAround + 8), 0.0f));
    tracks.assign ((std::size_t) (kFineLines * kFineTracks), 0.0f);
    floors.prepare (tracks.size(), fs / (kFineHop * R));
    taps.assign ((std::size_t) (18 * kFineLines), 0.0f);
    tail.assign ((std::size_t) maxChannels, std::vector<float> ((std::size_t) length, 0.0f));
    done.assign ((std::size_t) maxChannels, std::vector<float> ((std::size_t) (kFineHop * R), 0.0f));
    yr = yi = empty.re;
    reset();
}

void NeuralStudio::reset() noexcept
{
    begun = slept = false;
    age = 0;
    newest = frames = 0;
    wholes.fill (false);
    floors.reset();
    for (auto& t : tail)
        std::fill (t.begin(), t.end(), 0.0f);
    for (auto& t : done)
        std::fill (t.begin(), t.end(), 0.0f);
}

void NeuralStudio::analyse (const float* sound, Spectrum& s) noexcept
{
    const int length = (int) window.size();
    for (int i = 0; i < length; ++i)
        work[(std::size_t) i] = sound[i] * window[(std::size_t) i];
    std::fill (work.begin() + length, work.end(), 0.0f);
    fft.forward (work.data(), s.re.data(), s.im.data());
}

void NeuralStudio::levels (int at) noexcept
{
    const auto& s = mono[(std::size_t) at];
    auto& l = level[(std::size_t) at];
    const __m128 p = _mm_set1_ps (power);
    for (int k = 0; k < kFineLines + kFineAround; k += 4)
    {
        const __m128 a = _mm_loadu_ps (s.re.data() + k), b = _mm_loadu_ps (s.im.data() + k);
        _mm_storeu_ps (l.data() + k, db4 (_mm_mul_ps (_mm_add_ps (_mm_mul_ps (a, a), _mm_mul_ps (b, b)), p)));
    }
}

void NeuralStudio::tick (const float* sound, const float* const* channels, int count, const NeuralNet& net, int option, const GateWish& wish, bool whole) noexcept
{
    const int hopSize = kFineHop * R, length = kFineWindow * R;
    for (int c = 0; c < count; ++c)
    {
        auto& t = tail[(std::size_t) c];
        std::copy (t.begin() + hopSize, t.end(), t.begin()); // the part given out by the last call leaves
        std::fill (t.end() - hopSize, t.end(), 0.0f);
        std::fill (done[(std::size_t) c].begin(), done[(std::size_t) c].end(), 0.0f);
    }
    if (model == nullptr)
        return;
    newest = (newest + 1) % kKept;
    needed = kStudioAhead[option] / kFineHop;
    wholes[(std::size_t) newest] = whole;
    analyse (sound, mono[(std::size_t) newest]);
    levels (newest);
    for (int c = 0; c < count && count > 1; ++c)
        analyse (channels[c], spectra[(std::size_t) c][(std::size_t) newest]);
    if (++frames <= needed + 1) // the answered frame and its predecessor must exist
        return;

    const auto& m = *model;
    const int now = slot (needed), before = slot (needed + 1), after = slot (needed - 1), n = kFineLines, C = m.channels, r = m.references;
    const float* tokens = net.deepTokens();

    // gates of the bands
    alignas (16) float bandPower[kBands] {}, bandOdds[kBands], steer[kBands][8], context[kBands][16];
    const auto& s = mono[(std::size_t) now];
    for (int k = 1; k <= std::min (kFineSize / 2, lines - 1); ++k)
    {
        const float p = (s.re[(std::size_t) k] * s.re[(std::size_t) k] + s.im[(std::size_t) k] * s.im[(std::size_t) k]) * power, u = p * shares.up[(std::size_t) k];
        bandPower[shares.band[(std::size_t) k]] += p - u;
        bandPower[shares.band[(std::size_t) k] + 1] += u;
    }
    for (int b = 0; b < kBands; ++b)
    {
        alignas (16) float o[64];
        const float* t = tokens + (std::size_t) (b * C);
        m.studio.apply (t, o);
        for (int k = 0; k < m.studio.outputs; ++k)
            o[k] += m.studioBias[(std::size_t) (b * m.studio.outputs + k)];
        const float most = *std::max_element (o, o + r);
        float sum = 0.0f, mean = 0.0f;
        for (int k = 0; k < r; ++k)
        {
            const float p = exp1 (o[k] - most);
            sum += p;
            mean += p * net.levels()[(std::size_t) (b * r + k)];
        }
        const float slope = 1.15f * kNeper * exp1 (std::clamp (o[r + kStudioOptions + option], -3.0f, 3.0f));
        bandOdds[b] = o[r + option] + slope * (db1 (bandPower[b]) - mean / sum);
        m.fineSteer.apply (t, steer[b]);
        for (int k = 0; k < kFineTracks; ++k)
            steer[b][k] += m.fineRate[(std::size_t) (b * kFineTracks + k)];
        m.fineContext.apply (t, context[b]);
    }
    for (int b = 0; b < kBands; ++b)
        bands[(std::size_t) b] = m.exponent[(std::size_t) (b * (kLiveHeads + 1) + kLiveHeads)] * logLogistic1 (bandOdds[b] + wish.shift);
    for (int k = 0; k < lines; ++k)
    {
        const int b = shares.band[(std::size_t) k];
        odds[(std::size_t) k] = bandOdds[b] + shares.up[(std::size_t) k] * (bandOdds[b + 1] - bandOdds[b]);
    }

    // gates of the lines: the same small network for each
    const bool awake = wholes[(std::size_t) now];
    if (awake && slept && begun)
        floors.wake();
    slept = ! awake;
    constexpr int young = kYoung * 2 * kHop / kFineHop;
    age = ! begun ? 0 : awake ? std::min (age + 1, young) : age;
    const __m128 least = _mm_set1_ps (age > 0 && age < young ? 1.0f / (float) (age + 1) : 0.0f);
    const float *L = level[(std::size_t) now].data(), *P = level[(std::size_t) before].data(), *N = level[(std::size_t) after].data();
    double run = 0.0;
    const auto at = [L] (int k) { return L[std::max (k, 0)]; };
    for (int k = -kFineAround; k < kFineAround; ++k)
        run += at (k);
    for (int k = 0; k < n; ++k)
    {
        run += L[k + kFineAround];
        const float mean = (float) (run / (2 * kFineAround + 1));
        run -= at (k - kFineAround);
        const int b = shares.band[(std::size_t) k];
        const float u = shares.up[(std::size_t) k], d = 1.0f - u, l = L[k];
        alignas (16) float in[24], a[kFineInner], h[kFineInner], o[24], g[4], q[4];
        for (int i = 0; i < kFineTracks; ++i)
        {
            g[i] = d * steer[b][i] + u * steer[b + 1][i];
            q[i] = d * m.fineKappa[(std::size_t) (b * kFineTracks + i)] + u * m.fineKappa[(std::size_t) ((b + 1) * kFineTracks + i)];
        }
        float* t = tracks.data() + (std::size_t) (k * kFineTracks);
        const __m128 v = _mm_set1_ps (l), x = begun ? _mm_loadu_ps (t) : v, e = _mm_sub_ps (v, x);
        const __m128 z = _mm_max_ps (least, logistic4 (_mm_add_ps (_mm_load_ps (g), _mm_mul_ps (_mm_load_ps (q), _mm_max_ps (_mm_set1_ps (-kReach), _mm_min_ps (_mm_set1_ps (kReach), e))))));
        __m128 y = _mm_add_ps (x, _mm_mul_ps (z, e));
        if (begun && ! awake)
            y = x; // asleep
        _mm_storeu_ps (t, y);
        if (awake && floors.active())
        {
            for (int i = 0; i < kFineTracks; ++i)
                if (q[i] < 0.0f)
                    t[i] = std::max (t[i], floors.least ((std::size_t) (k * kFineTracks + i), l));
            y = _mm_loadu_ps (t);
        }
        _mm_store_ps (in, soft4 (_mm_sub_ps (v, y)));
        _mm_store_ps (in + 4, soft4 (_mm_set_ps (L[k + 1] - l, at (k - 1) - l, N[k] - l, P[k] - l)));
        in[8] = soft1 (l - mean);
        in[9] = 0.25f * odds[(std::size_t) k];
        for (int i = 0; i < kFineContext; ++i)
            in[10 + i] = d * context[b][i] + u * context[b + 1][i];
        m.fine1.apply (in, a);
        for (float& f : a)
            f = std::max (f, 0.0f);
        m.fine2.apply (a, h);
        for (float& f : h)
            f = std::max (f, 0.0f);
        m.fine3.apply (h, o);
        odds[(std::size_t) k] += 4.0f * o[0];
        for (int i = 0; i < 18; i += 4) // tanh x = 2 sigmoid (2 x) - 1
        {
            const __m128 f = _mm_loadu_ps (o + 1 + i);
            alignas (16) float y4[4];
            _mm_store_ps (y4, _mm_sub_ps (_mm_mul_ps (_mm_set1_ps (2.0f), logistic4 (_mm_add_ps (f, f))), _mm_set1_ps (1.0f)));
            for (int j = 0; j < 4 && i + j < 18; ++j)
                taps[(std::size_t) ((i + j) * n + k)] = y4[j];
        }
    }
    begun = begun || awake; // (it begins anew until the first frame is whole)
    if (awake)
        floors.note (tracks.data());

    // the sound: gates, the short filter, back to samples
    const __m128 shift = _mm_set1_ps (wish.shift);
    for (int k = 0; k < lines; k += 4)
    {
        const __m128 o = _mm_add_ps (_mm_loadu_ps (odds.data() + k), shift);
        _mm_storeu_ps (share.data() + k, logistic4 (o));
        _mm_storeu_ps (gain.data() + k, exp4 (_mm_mul_ps (_mm_loadu_ps (exponent.data() + k), logLogistic4 (o))));
    }
    const float shut = wish.shut(), open = wish.extra - shut;
    const int slots[3] = { before, now, after };
    for (int c = 0; c < count; ++c)
    {
        const auto& kept = count > 1 ? spectra[(std::size_t) c] : mono;
        const auto& X = kept[(std::size_t) now];
        for (int k = 0; k < lines; ++k)
        {
            const float g = shut + open * gain[(std::size_t) k];
            yr[(std::size_t) k] = X.re[(std::size_t) k] * g;
            yi[(std::size_t) k] = X.im[(std::size_t) k] * g;
        }
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
            {
                const auto& F = kept[(std::size_t) slots[i]];
                const float *tr = taps.data() + (std::size_t) (2 * (3 * i + j) * n), *ti = tr + n;
                for (int k = j == 0 ? 1 : 0; k < n; ++k)
                {
                    const float g = share[(std::size_t) k], f = 4.0f * g * (1.0f - g) * open;
                    const float a = F.re[(std::size_t) (k + j - 1)], b = F.im[(std::size_t) (k + j - 1)];
                    yr[(std::size_t) k] += f * (tr[k] * a - ti[k] * b);
                    yi[(std::size_t) k] += f * (tr[k] * b + ti[k] * a);
                }
            }
        yi[0] = 0.0f;
        yi[(std::size_t) (lines - 1)] = 0.0f;
        fft.inverse (yr.data(), yi.data(), work.data());
        auto& t = tail[(std::size_t) c];
        for (int i = 0; i < length; ++i)
            t[(std::size_t) i] += work[(std::size_t) i] * window[(std::size_t) i] * (1.0f / 1.5f);
        std::copy (t.begin(), t.begin() + hopSize, done[(std::size_t) c].begin()); // no later frame reaches these samples
    }
}

} // namespace zygote::dsp

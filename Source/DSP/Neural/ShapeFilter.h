#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Filters/Polyphase.h"
#include "DSP/Neural/NeuralNet.h"

namespace zygote::dsp
{
/** The gains of the 32 bands as a sound (docs/NEURAL_DESIGN.md section 6; ML/zgml/shape.py): a filter for every hop, faded from the last one.
    Its magnitude is exactly that of the gains; how much of its phase is that of a minimum-phase filter depends on the delay it may use:

        ln H = c_0 + sum_(n >= 1) c_n ((1 + b_n) z^-n + (1 - b_n) z^n),   b_n = min (1, (n / d)^2)      (c: cepstrum of ln G)

    Without delay it is the minimum-phase filter, which shakes the harmonics of a voice when gates between them move; 2.7 ms remove most of
    that. While all gains are one the filter is not computed and the samples pass bit for bit, d samples late. */
class ShapeFilter
{
public:
    static constexpr int kSize = 1024, kTaps = 512, kLongest = 896; // transform; taps behind the centre; taps at the longest delay

    void prepare (double fs, int channels)
    {
        R = NeuralNet::factorFor (fs);
        hop = neural::kHop * R;
        most = kLongest * R;
        const int size = kSize * R, half = size / 2;
        fft.prepare (size);
        shares.prepare (size, NeuralNet::nominalRate (fs));     // where the network heard the bands
        re.assign ((std::size_t) (half + 1), 0.0f);
        im = re;
        time.assign ((std::size_t) size, 0.0f);
        filters.assign ((std::size_t) (2 * most), 0.0f);
        for (int o = 0; o < neural::kLiveOptions; ++o)
        {
            auto& p = plans[(std::size_t) o];
            const int d = p.delay = neural::kLive[o].delay * R;
            p.length = std::min (d + kTaps * R, most);
            p.early.assign ((std::size_t) half, 0.0f);
            for (int n = 1; n < half; ++n)
                p.early[(std::size_t) n] = d > 0 && n < d ? (float) (1.0 - ((double) n / d) * ((double) n / d)) : 0.0f;
            p.fade.assign ((std::size_t) p.length, 1.0f);
            const int fall = std::min (kTaps * R / 2, p.length - d - 1), rise = std::min (16 * R, d);
            for (int i = 0; i < fall; ++i)
                p.fade[(std::size_t) (p.length - fall + i)] = (float) square (std::cos (0.5 * kPi * (i + 0.5) / fall));
            for (int i = 0; i < rise; ++i)
                p.fade[(std::size_t) i] = (float) square (std::sin (0.5 * kPi * (i + 0.5) / rise));
            p.turnRe.resize ((std::size_t) (half + 1));
            p.turnIm.resize ((std::size_t) (half + 1));
            for (int k = 0; k <= half; ++k)
            {
                const double a = -2.0 * kPi * (double) ((long long) k * d % size) / size;
                p.turnRe[(std::size_t) k] = (float) std::cos (a);
                p.turnIm[(std::size_t) k] = (float) std::sin (a);
            }
        }
        history.assign ((std::size_t) channels, std::vector<float> ((std::size_t) (2 * most), 0.0f));
        exact.resize ((std::size_t) channels);
        for (auto& e : exact)
            e.prepare (neural::kLive[neural::kLiveOptions - 1].delay * R + 1);
        restart (0);
    }

    /** Empties the filter and sets its delay: that of neural::kLive[option]. */
    void restart (int option) noexcept
    {
        if (filters.empty())
            return;
        chosen = (std::size_t) std::clamp (option, 0, neural::kLiveOptions - 1);
        for (auto& h : history)
            std::fill (h.begin(), h.end(), 0.0f);
        for (auto& e : exact)
            e.reset();
        std::fill (filters.begin(), filters.end(), 0.0f);
        const int d = plans[chosen].delay;
        filters[(std::size_t) d] = filters[(std::size_t) (most + d)] = 1.0f;
        neutral[0] = neutral[1] = true;
        at = place = 0;
    }

    /** Begins the fade to the filter with these gains (natural logarithms, one per band). Call it once per hop. */
    void set (const float* logGain) noexcept
    {
        std::copy (filters.begin() + most, filters.end(), filters.begin());
        neutral[0] = neutral[1];
        place = 0;
        float* h = filters.data() + most;
        const auto& p = plans[chosen];
        neutral[1] = std::all_of (logGain, logGain + neural::kBands, [] (float g) { return std::abs (g) < 1.0e-4f; }); // 0.001 dB
        if (neutral[1])
        {
            std::fill (h, h + p.length, 0.0f);
            h[p.delay] = 1.0f;
            return;
        }
        const int size = kSize * R, half = size / 2;
        float g[neural::kBands];
        for (int b = 0; b < neural::kBands; ++b)
            g[b] = std::max (logGain[b], -6.90775527898213705f); // -60 dB
        for (int k = 0; k <= half; ++k)
        {
            const int b = shares.band[(std::size_t) k];
            re[(std::size_t) k] = g[b] + shares.up[(std::size_t) k] * (g[b + 1] - g[b]);
        }
        std::fill (im.begin(), im.end(), 0.0f);
        fft.inverse (re.data(), im.data(), time.data());         // the cepstrum: the same on both sides
        for (int n = 1; n < half; ++n)
        {
            const float c = time[(std::size_t) n], e = p.early[(std::size_t) n]; // what the delay allows to come before the centre
            time[(std::size_t) n] = c * (2.0f - e);
            time[(std::size_t) (size - n)] = c * e;
        }
        fft.forward (time.data(), re.data(), im.data());
        for (int k = 0; k < half; k += 4)
        {
            __m128 s, c;
            const __m128 m = neural::exp4 (_mm_loadu_ps (re.data() + k)), u = _mm_loadu_ps (p.turnRe.data() + k), v = _mm_loadu_ps (p.turnIm.data() + k);
            neural::sinCos4 (_mm_loadu_ps (im.data() + k), s, c);
            _mm_storeu_ps (re.data() + k, _mm_mul_ps (m, _mm_sub_ps (_mm_mul_ps (c, u), _mm_mul_ps (s, v))));
            _mm_storeu_ps (im.data() + k, _mm_mul_ps (m, _mm_add_ps (_mm_mul_ps (c, v), _mm_mul_ps (s, u))));
        }
        re[(std::size_t) half] = neural::exp1 (re[(std::size_t) half]) * p.turnRe[(std::size_t) half];
        im[0] = im[(std::size_t) half] = 0.0f;
        fft.inverse (re.data(), im.data(), time.data());
        for (int i = 0; i < p.length; ++i)
            h[i] = time[(std::size_t) i] * p.fade[(std::size_t) i];
    }

    /** One sample of every channel, in place. */
    void process (double* v, int channels) noexcept
    {
        at = (at == 0 ? most : at) - 1;
        const float ramp = ((float) place + 0.5f) / (float) hop;
        place = std::min (place + 1, hop - 1);
        const auto& p = plans[chosen];
        for (int c = 0; c < channels; ++c)
        {
            float* h = history[(std::size_t) c].data();
            h[at] = h[at + most] = (float) v[c];
            exact[(std::size_t) c].push (v[c]);
            if (neutral[0] && neutral[1])
            {
                v[c] = exact[(std::size_t) c].read (p.delay);
                continue;
            }
            float y[2];
            if (simd::avxActive())
                simd::dotRowsAvx (filters.data(), most, 2, h + at, p.length, y);
            else
                for (int i = 0; i < 2; ++i)
                    y[i] = PolyphaseInterpolatorF::dot (filters.data() + i * most, h + at, p.length);
            v[c] = (double) (y[0] + ramp * (y[1] - y[0]));
        }
    }

    [[nodiscard]] const float* newest() const noexcept { return filters.data() + most; }
    [[nodiscard]] int length() const noexcept { return plans[chosen].length; }

private:
    struct Plan
    {
        int delay = 0, length = kTaps;
        std::vector<float> early;            // 1 - b_n: share of a coefficient of the cepstrum that may lie before the centre
        std::vector<float> fade;
        std::vector<float> turnRe, turnIm;   // the delay itself
    };
    static double square (double x) noexcept { return x * x; }

    int R = 1, hop = 128, most = kLongest, at = 0, place = 0;
    std::array<Plan, neural::kLiveOptions> plans;
    std::size_t chosen = 0;
    RealFft fft;
    BandShares shares;
    std::vector<float> re, im, time, filters;
    std::vector<std::vector<float>> history;
    std::vector<DelayLine> exact;            // the same samples in full precision, for open gates
    bool neutral[2] { true, true };
};

} // namespace zygote::dsp

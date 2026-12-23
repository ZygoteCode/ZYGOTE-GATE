#pragma once

#include "DSP/Filters/Polyphase.h"
#include "DSP/Neural/NeuralNet.h"

namespace zygote::dsp
{
/** The gains of the 32 bands as a sound without delay (docs/NEURAL_DESIGN.md section 6; ML/zgml/shape.py): a minimum-phase filter of 10.7 ms
    for every hop, faded from the last one. Of all causal filters with the wanted magnitude response it releases its energy first. While all
    gains are one the filter is not computed and the samples pass bit for bit. */
class ShapeFilter
{
public:
    static constexpr int kSize = 1024, kTaps = 512;

    void prepare (double fs, int channels)
    {
        R = NeuralNet::factorFor (fs);
        hop = neural::kHop * R;
        taps = kTaps * R;
        fft.prepare (kSize * R);
        shares.prepare (kSize * R, fs);
        const auto n = (std::size_t) (kSize * R);
        re.assign (n / 2 + 1, 0.0f);
        im = re;
        time.assign (n, 0.0f);
        filters.assign ((std::size_t) (2 * taps), 0.0f);
        fade.assign ((std::size_t) taps, 1.0f);
        for (int i = taps / 2; i < taps; ++i)
        {
            const double c = std::cos (0.5 * kPi * (i - taps / 2 + 0.5) / (taps / 2));
            fade[(std::size_t) i] = (float) (c * c);
        }
        history.assign ((std::size_t) channels, std::vector<float> ((std::size_t) (2 * taps), 0.0f));
        reset();
    }

    void reset() noexcept
    {
        for (auto& h : history)
            std::fill (h.begin(), h.end(), 0.0f);
        std::fill (filters.begin(), filters.end(), 0.0f);
        filters[0] = filters[(std::size_t) taps] = 1.0f;
        neutral[0] = neutral[1] = true;
        at = 0;
        place = 0;
    }

    /** Begins the fade to the filter with these gains (natural logarithms, one per band). Call it once per hop. */
    void set (const float* logGain) noexcept
    {
        std::copy (filters.begin() + taps, filters.end(), filters.begin());
        neutral[0] = neutral[1];
        place = 0;
        float* h = filters.data() + taps;
        neutral[1] = std::all_of (logGain, logGain + neural::kBands, [] (float g) { return std::abs (g) < 1.0e-4f; }); // 0.001 dB
        if (neutral[1])
        {
            std::fill (h, h + taps, 0.0f);
            h[0] = 1.0f;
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
        fft.inverse (re.data(), im.data(), time.data());         // the cepstrum of the magnitude response
        for (int i = 1; i < half; ++i)
            time[(std::size_t) i] *= 2.0f;                       // folded to the causal side: minimum phase
        std::fill (time.begin() + half + 1, time.end(), 0.0f);
        fft.forward (time.data(), re.data(), im.data());
        for (int k = 0; k + 4 <= half; k += 4)
        {
            __m128 s, c;
            const __m128 m = neural::exp4 (_mm_loadu_ps (re.data() + k));
            neural::sinCos4 (_mm_loadu_ps (im.data() + k), s, c);
            _mm_storeu_ps (re.data() + k, _mm_mul_ps (m, c));
            _mm_storeu_ps (im.data() + k, _mm_mul_ps (m, s));
        }
        re[(std::size_t) half] = std::exp (re[(std::size_t) half]);
        im[(std::size_t) half] = 0.0f;
        fft.inverse (re.data(), im.data(), time.data());
        for (int i = 0; i < taps; ++i)
            h[i] = time[(std::size_t) i] * fade[(std::size_t) i];
    }

    /** One sample of every channel, in place. */
    void process (double* v, int channels) noexcept
    {
        at = (at == 0 ? taps : at) - 1;
        const float ramp = ((float) place + 0.5f) / (float) hop;
        place = std::min (place + 1, hop - 1);
        for (int c = 0; c < channels; ++c)
        {
            float* h = history[(std::size_t) c].data();
            h[at] = h[at + taps] = (float) v[c];
            if (neutral[0] && neutral[1])
                continue;
            float y[2];
            if (simd::avxActive())
                simd::dotRowsAvx (filters.data(), taps, 2, h + at, taps, y);
            else
                for (int i = 0; i < 2; ++i)
                    y[i] = PolyphaseInterpolatorF::dot (filters.data() + i * taps, h + at, taps);
            v[c] = (double) (y[0] + ramp * (y[1] - y[0]));
        }
    }

    [[nodiscard]] const float* newest() const noexcept { return filters.data() + taps; }
    [[nodiscard]] int length() const noexcept { return taps; }

private:
    int R = 1, hop = 128, taps = kTaps, at = 0, place = 0;
    RealFft fft;
    BandShares shares;
    std::vector<float> re, im, time, filters, fade;
    std::vector<std::vector<float>> history;
    bool neutral[2] { true, true };
};

} // namespace zygote::dsp

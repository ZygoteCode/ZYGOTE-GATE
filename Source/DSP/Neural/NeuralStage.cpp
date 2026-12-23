#include "DSP/Neural/NeuralStage.h"

namespace zygote::dsp
{
using namespace neural;

void NeuralStage::prepare (double fs, int maxChannels)
{
    R = NeuralNet::factorFor (fs);
    hopSize = kHop * R;
    window = kFineWindow * R;
    net.prepare (model, fs);
    studio.prepare (model, fs, maxChannels);
    filter.prepare (fs, maxChannels);
    delay.resize ((std::size_t) maxChannels);
    for (auto& d : delay)
        d.prepare (kLiveHops[kLiveOptions - 1] * hopSize + 1);
    mono.assign ((std::size_t) (2 * window), 0.0f);
    sound.assign ((std::size_t) maxChannels, mono);
    pointers.assign ((std::size_t) maxChannels, nullptr);
    easeStep = hopSize / (0.35 * fs);
    smooth = (float) std::exp (-hopSize / (0.012 * fs));
    reset();
}

void NeuralStage::reset() noexcept
{
    net.reset();
    ease = 0.0;
    voiceNow = voiceAhead = breathNow = 0.0f;
    voices.fill (0.0f);
    breaths.fill (0.0f);
    logGain.fill (0.0f);
    std::fill (mono.begin(), mono.end(), 0.0f);
    at = inHop = hops = filled = skip = skipStudio = 0;
    loudest = 0.0f;
    together = apart = 0.0;
    firstOnly = false;
    restart();
}

void NeuralStage::restart() noexcept
{
    for (auto& d : delay)
        d.reset();
    for (auto& s : sound)
        std::fill (s.begin(), s.end(), 0.0f);
    filter.reset();
    studio.reset();
    given = 0;
}

int NeuralStage::latencyFor (const NeuralSettings& s) const noexcept
{
    if (model == nullptr)
        return 0;
    switch (s.mode)
    {
        case NeuralMode::Live:   return kLiveHops[std::clamp (s.lookahead, 0, kLiveOptions - 1)] * hopSize;
        case NeuralMode::Studio: return studio.latency (std::clamp (s.quality, 0, kStudioOptions - 1));
        case NeuralMode::Off:
        case NeuralMode::Count:  break;
    }
    return 0;
}

void NeuralStage::set (const NeuralSettings& s) noexcept
{
    const bool wasRunning = isRunning();
    settings = s;
    settings.lookahead = std::clamp (s.lookahead, 0, kLiveOptions - 1);
    settings.quality = std::clamp (s.quality, 0, kStudioOptions - 1);
    wish.shift = (float) (std::clamp (s.sensitivityDb, -24.0, 24.0) * kNeper);
    if (! wasRunning && isRunning()) // what the network heard before it was switched off is old
    {
        net.reset();
        ease = 0.0;
        hops = inHop = filled = 0;
        loudest = 0.0f;
    }
}

void NeuralStage::hop (int channels) noexcept
{
    filled = loudest > 1.0e-7f ? std::min (filled + hopSize, window) : 0; // -140 dBFS
    loudest = 0.0f;
    if (apart > 0.0)
        firstOnly = together < (firstOnly ? 0.10 : 0.02) * apart;
    together = apart = 0.0;
    if (++hops <= skip)
        return;
    const bool trunk = (hops & 1) != 0;                                     // the trunk ends its windows 128 samples after a multiple of 256
    const float* end = mono.data() + at + window;                       // one past the newest sample
    if (filled > 0)
    {
        net.hop (end - kLong * R, filled, trunk);
        ease = std::min (1.0, ease + easeStep);
    }
    const auto& p = net.voice();
    const auto recent = (std::size_t) (hops % kPast), last = (std::size_t) ((hops + kPast - 1) % kPast);
    voices[recent] = logistic1 (p[0]) + smooth * (voices[last] - logistic1 (p[0]));
    breaths[recent] = logistic1 (p[1]) + smooth * (breaths[last] - logistic1 (p[1]));
    const int behind = latencyFor (settings) / hopSize;
    voiceNow = voices[(std::size_t) ((hops + kPast - behind) % kPast)];
    breathNow = breaths[(std::size_t) ((hops + kPast - behind) % kPast)];
    voiceAhead = 0.0f;
    for (int i = 0; i <= behind; ++i)
        voiceAhead = std::max (voiceAhead, voices[(std::size_t) ((hops + kPast - i) % kPast)]);
    // what a closed gate lets through now: the range, less of it while somebody speaks if only the pauses are to be cleaned
    const double open = clamp01 (1.0 - clamp01 (settings.underVoice)) * voiceAhead;
    wish.least = (float) dbToAmplitude (-std::max (0.0, settings.rangeDb) * (1.0 - open) * ease);
    wish.extra = (float) dbToAmplitude (-std::max (0.0, settings.rangeDb) * (1.0 - clamp01 (settings.breath)) * breathNow * ease);

    if (settings.mode == NeuralMode::Live)
    {
        if (filled > 0)
        {
            const float* o = net.odds (settings.lookahead);
            const float a = wish.least, extra = std::log (std::max (1.0e-6f, wish.extra));
            for (std::size_t b = 0; b < kBands; ++b)
                logGain[b] = std::log (std::max (1.0e-6f, a + (1.0f - a) * logistic1 (o[b] + wish.shift))) + extra;
        }
        filter.set (logGain.data());
    }
    else if (settings.mode == NeuralMode::Studio && (hops & 3) == 1 && hops > skipStudio) // right after a step of the trunk
    {
        for (int c = 0; c < channels; ++c)
            pointers[(std::size_t) c] = sound[(std::size_t) c].data() + at;
        studio.tick (mono.data() + at, pointers.data(), channels, net, settings.quality, wish);
        given = 0;
        for (std::size_t b = 0; b < kBands; ++b) // for the display
            logGain[b] = std::log (std::max (1.0e-6f, wish.extra * (wish.least + (1.0f - wish.least) * logistic1 (studio.bandOdds()[b] + wish.shift))));
    }
}

void NeuralStage::process (double* v, int channels) noexcept
{
    if (! isRunning())
        return;
    double sum = 0.0, squares = 0.0;
    for (int c = 0; c < channels; ++c)
    {
        sum += v[c];
        squares += v[c] * v[c];
    }
    sum /= channels;
    together += sum * sum;
    apart += squares / channels;
    const float m = (float) (firstOnly ? v[0] : sum);
    mono[(std::size_t) at] = mono[(std::size_t) (at + window)] = m;
    loudest = std::max (loudest, (float) std::sqrt (squares));
    if (settings.mode == NeuralMode::Studio)
        for (int c = 0; c < channels; ++c)
        {
            auto& s = sound[(std::size_t) c];
            s[(std::size_t) at] = s[(std::size_t) (at + window)] = (float) v[c];
        }
    at = at + 1 == window ? 0 : at + 1;

    if (settings.mode == NeuralMode::Live)
    {
        const int d = kLiveHops[settings.lookahead] * hopSize;
        for (int c = 0; c < channels && d > 0; ++c)
        {
            delay[(std::size_t) c].push (v[c]);
            v[c] = delay[(std::size_t) c].read (d);
        }
        filter.process (v, channels);
    }
    else
    {
        for (int c = 0; c < channels; ++c)
            v[c] = (double) studio.output (c)[given];
        given = std::min (given + 1, studio.hop() - 1);
    }
    if (++inHop == hopSize)
    {
        inHop = 0;
        hop (channels);
    }
}

} // namespace zygote::dsp

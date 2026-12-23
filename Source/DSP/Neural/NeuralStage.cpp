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
    at = inHop = hops = filled = skip = skipStudio = sinceWork = 0;
    loudest = 0.0f;
    together = apart = 0.0;
    firstOnly = false;
    restart();
}

void NeuralStage::restart() noexcept
{
    for (auto& s : sound)
        std::fill (s.begin(), s.end(), 0.0f);
    filter.restart (settings.lookahead);
    studio.reset();
    net.restartDeep();
    given = 0;
}

int NeuralStage::latencyFor (const NeuralSettings& s) const noexcept
{
    if (model == nullptr)
        return 0;
    switch (s.mode)
    {
        case NeuralMode::Live:   return kLive[std::clamp (s.lookahead, 0, kLiveOptions - 1)].delay * R;
        case NeuralMode::Studio: return studio.latency (std::clamp (s.quality, 0, kStudioOptions - 1));
        case NeuralMode::Off:
        case NeuralMode::Count:  break;
    }
    return 0;
}

void NeuralStage::set (const NeuralSettings& s) noexcept
{
    const bool wasRunning = isRunning();
    const int before = settings.lookahead;
    settings = s;
    settings.lookahead = std::clamp (s.lookahead, 0, kLiveOptions - 1);
    settings.quality = std::clamp (s.quality, 0, kStudioOptions - 1);
    if (settings.lookahead != before) // the delay is part of the filter
        filter.restart (settings.lookahead);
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
        net.hop (end - kLong * R, filled, trunk, settings.mode == NeuralMode::Studio && (hops & 3) == 1, settings.mode == NeuralMode::Live);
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
            const auto& choice = kLive[settings.lookahead];
            const float *o = net.odds (choice.early), *q = net.odds (choice.late);
            const float* power = model->exponent.data();
            const float a = wish.least, extra = std::log (std::max (1.0e-6f, wish.extra));
            for (std::size_t b = 0; b < kBands; ++b)
            {
                const float* row = power + b * (kLiveHeads + 1);
                const float odds = 0.5f * (o[b] + q[b]) + wish.shift, exponent = 0.5f * (row[choice.early] + row[choice.late]);
                logGain[b] = std::log (std::max (1.0e-6f, a + (1.0f - a) * exp1 (exponent * logLogistic1 (odds)))) + extra;
            }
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
            logGain[b] = std::log (std::max (1.0e-6f, wish.extra * (wish.least + (1.0f - wish.least) * exp1 (studio.bandGains()[b]))));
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
        filter.process (v, channels); // (the look-ahead is part of the filter)
    else
    {
        for (int c = 0; c < channels; ++c)
            v[c] = (double) studio.output (c)[given];
        given = std::min (given + 1, studio.hop() - 1);
    }
    if (++sinceWork >= net.pace())
    {
        sinceWork = 0;
        net.advance();
    }
    if (++inHop == hopSize)
    {
        inHop = 0;
        hop (channels);
    }
}

} // namespace zygote::dsp

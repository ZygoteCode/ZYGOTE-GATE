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
    easeStep = hopSize / (0.2 * fs);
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

void NeuralStage::flush() noexcept
{
    std::fill (mono.begin(), mono.end(), 0.0f);
    voices.fill (0.0f);
    breaths.fill (0.0f);
    logGain.fill (0.0f);
    voiceNow = voiceAhead = breathNow = 0.0f;
    filled = 0;
    loudest = 0.0f;
    restart();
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
        hops = inHop = 0;
        flush();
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
    if (hops >= 1 << 24)
        hops -= 1 << 23; // (a multiple of everything that is counted with it)
    const bool trunk = (hops & 1) != 0;                                     // the trunk ends its windows 128 samples after a multiple of 256
    const float* end = mono.data() + at + window;                       // one past the newest sample
    if (filled > 0)
    {
        net.hop (end - kLong * R, filled, trunk, settings.mode == NeuralMode::Studio && (hops & 3) == 1, settings.mode == NeuralMode::Live);
        ease = std::min (1.0, ease + easeStep);
    }
    const auto& p = net.voice();
    const auto recent = (std::size_t) (hops % kPast), last = (std::size_t) ((hops + kPast - 1) % kPast);
    const float speaks = filled > 0 ? logistic1 (p[0]) : 0.0f, breathes = filled > 0 ? logistic1 (p[1]) : 0.0f; // nobody does in digital silence
    voices[recent] = speaks + smooth * (voices[last] - speaks);
    breaths[recent] = breathes + smooth * (breaths[last] - breathes);
    const int behind = latencyFor (settings) / hopSize;
    voiceNow = voices[(std::size_t) ((hops + kPast - behind) % kPast)];
    breathNow = breaths[(std::size_t) ((hops + kPast - behind) % kPast)];
    voiceAhead = 0.0f;
    for (int i = 0; i <= behind; ++i)
        voiceAhead = std::max (voiceAhead, voices[(std::size_t) ((hops + kPast - i) % kPast)]);
    // what a closed gate lets through now: the range, less of it while somebody speaks if only the pauses are to be cleaned
    const double open = clamp01 (1.0 - clamp01 (settings.underVoice)) * voiceAhead;
    wish.least = (float) dbToAmplitude (-std::max (0.0, settings.rangeDb) * (1.0 - open) * ease);
    // STUDIO answers a whole frame at once: the breath counts that sounds in its middle, 6 hops after its first sample
    const float breathHere = settings.mode == NeuralMode::Studio ? breaths[(std::size_t) ((hops + kPast - behind + 6) % kPast)] : breathNow;
    wish.extra = (float) dbToAmplitude (-std::max (0.0, settings.rangeDb) * (1.0 - clamp01 (settings.breath)) * breathHere * ease);
    const float shut = wish.shut(), open_ = wish.extra - shut;

    if (settings.mode == NeuralMode::Live)
    {
        if (filled > 0)
        {
            const auto& choice = kLive[settings.lookahead];
            const float *o = net.odds (choice.early), *q = net.odds (choice.late);
            const float* power = model->exponent.data();
            for (std::size_t b = 0; b < kBands; ++b)
            {
                const float* row = power + b * (kLiveHeads + 1);
                const float odds = 0.5f * (o[b] + q[b]) + wish.shift, exponent = 0.5f * (row[choice.early] + row[choice.late]);
                logGain[b] = std::log (std::max (1.0e-6f, shut + open_ * exp1 (exponent * logLogistic1 (odds))));
            }
        }
        filter.set (logGain.data());
    }
    else if (settings.mode == NeuralMode::Studio && (hops & 3) == 1 && hops > skipStudio) // right after a step of the trunk
    {
        for (int c = 0; c < channels; ++c)
            pointers[(std::size_t) c] = sound[(std::size_t) c].data() + at;
        studio.tick (mono.data() + at, pointers.data(), channels, net, settings.quality, wish, filled >= window);
        given = 0;
        for (std::size_t b = 0; b < kBands; ++b) // for the display
            logGain[b] = std::log (std::max (1.0e-6f, shut + open_ * exp1 (studio.bandGains()[b])));
    }
}

void NeuralStage::process (double* v, int channels) noexcept
{
    if (! isRunning())
        return;
    double sum = 0.0, squares = 0.0;
    for (int c = 0; c < channels; ++c)
    {
        v[c] = std::clamp (v[c], -1.0e6, 1.0e6); // beyond +120 dBFS a sum of products could stop being a number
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

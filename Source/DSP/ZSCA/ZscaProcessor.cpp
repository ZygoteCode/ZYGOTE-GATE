#include "DSP/ZSCA/ZscaProcessor.h"

#include "DSP/Core/Denormals.h"
#include "DSP/Core/OnePole.h"

namespace zygote::dsp
{
void ZscaProcessor::prepare (double sampleRate, int, int) noexcept
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    aGain = onePoleCoefficient (0.010, fs);
    bypassStep = 1.0 / (0.020 * fs);
    reset();
}

void ZscaProcessor::reset() noexcept
{
    gIn = gInTarget;
    gOut = gOutTarget;
    bypassMix = target.bypass ? 1.0 : 0.0;
}

void ZscaProcessor::setParameters (const ZscaParameters& p) noexcept
{
    target = p;
    gInTarget = dbToAmplitude (std::clamp (p.inputGainDb, -48.0, 48.0));
    gOutTarget = dbToAmplitude (std::clamp (p.outputGainDb, -48.0, 48.0));
}

void ZscaProcessor::process (float* const* channels, int numChannels, const float* const*, int, int numSamples) noexcept
{
    ScopedFlushDenormals noDenormals;
    const int C = std::min (numChannels, kMaxChannels);
    const double bypassTarget = target.bypass ? 1.0 : 0.0;
    for (int n = 0; n < numSamples; ++n)
    {
        gIn = gInTarget + aGain * (gIn - gInTarget);
        gOut = gOutTarget + aGain * (gOut - gOutTarget);
        if (bypassMix < bypassTarget)
            bypassMix = std::min (bypassTarget, bypassMix + bypassStep);
        else if (bypassMix > bypassTarget)
            bypassMix = std::max (bypassTarget, bypassMix - bypassStep);
        for (int c = 0; c < C; ++c)
        {
            const double u = sanitise ((double) channels[c][n]);
            const double y = u * gIn * gOut;
            channels[c][n] = (float) (y + bypassMix * (u - y));
        }
    }
}

} // namespace zygote::dsp

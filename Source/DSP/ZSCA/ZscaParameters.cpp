#include "DSP/ZSCA/ZscaParameters.h"

namespace zygote::dsp
{
const char* neuralModeName (NeuralMode m) noexcept
{
    switch (m)
    {
        case NeuralMode::Off:    return "Off";
        case NeuralMode::Live:   return "Live";
        case NeuralMode::Studio: return "Studio";
        case NeuralMode::Count:  break;
    }
    return "Off";
}

const char* modeName (ZscaMode m) noexcept
{
    switch (m)
    {
        case ZscaMode::VocalCleanup:     return "Vocal Cleanup";
        case ZscaMode::Podcast:          return "Podcast";
        case ZscaMode::Broadcast:        return "Broadcast";
        case ZscaMode::Singing:          return "Singing";
        case ZscaMode::Streaming:        return "Streaming";
        case ZscaMode::Instrumental:     return "Instrumental";
        case ZscaMode::TransientControl: return "Transient Control";
        case ZscaMode::Transparent:      return "Transparent";
        case ZscaMode::Count:            break;
    }
    return "Vocal Cleanup";
}

const char* detectorName (DetectorMode d) noexcept
{
    switch (d)
    {
        case DetectorMode::Peak:   return "Peak";
        case DetectorMode::Rms:    return "RMS";
        case DetectorMode::Hybrid: return "Hybrid";
        case DetectorMode::Count:  break;
    }
    return "Hybrid";
}

const char* expanderCharacterName (ExpanderCharacter c) noexcept
{
    switch (c)
    {
        case ExpanderCharacter::Custom:     return "Custom";
        case ExpanderCharacter::Gentle:     return "Gentle";
        case ExpanderCharacter::Moderate:   return "Moderate";
        case ExpanderCharacter::Aggressive: return "Aggressive";
        case ExpanderCharacter::Adaptive:   return "Adaptive";
        case ExpanderCharacter::Count:      break;
    }
    return "Custom";
}

const char* floorModeName (FloorMode f) noexcept
{
    switch (f)
    {
        case FloorMode::Auto:   return "Auto";
        case FloorMode::Hold:   return "Hold";
        case FloorMode::Manual: return "Manual";
        case FloorMode::Count:  break;
    }
    return "Auto";
}

const char* sidechainSourceName (SidechainSource s) noexcept
{
    return s == SidechainSource::External ? "External" : "Internal";
}

const char* coordinationName (Coordination c) noexcept
{
    return c == Coordination::Serial ? "Serial" : "Coordinated";
}

const char* oversamplingName (Oversampling o) noexcept
{
    switch (o)
    {
        case Oversampling::X1:    return "1x";
        case Oversampling::X2:    return "2x";
        case Oversampling::X4:    return "4x";
        case Oversampling::X8:    return "8x";
        case Oversampling::Count: break;
    }
    return "4x";
}

const char* latencyModeName (LatencyMode m) noexcept
{
    switch (m)
    {
        case LatencyMode::Standard: return "Standard";
        case LatencyMode::Compact:  return "Compact";
        case LatencyMode::Zero:     return "Zero";
        case LatencyMode::CompactTp: return "Compact TP";
        case LatencyMode::Count:    break;
    }
    return "Standard";
}

const char* releaseStyleName (ReleaseStyle r) noexcept
{
    switch (r)
    {
        case ReleaseStyle::Mode:   return "Mode";
        case ReleaseStyle::Clean:  return "Clean";
        case ReleaseStyle::Smooth: return "Smooth";
        case ReleaseStyle::Punchy: return "Punchy";
        case ReleaseStyle::Dense:  return "Dense";
        case ReleaseStyle::Count:  break;
    }
    return "Mode";
}

const char* gateFunctionName (GateFunction f) noexcept
{
    return f == GateFunction::Duck ? "Duck" : "Gate";
}

const char* thresholdModeName (ThresholdMode m) noexcept
{
    return m == ThresholdMode::Adaptive ? "Adaptive" : "Absolute";
}

const char* expanderModeName (ExpanderMode m) noexcept
{
    return m == ExpanderMode::Upward ? "Upward" : "Downward";
}

const char* stereoModeName (StereoMode m) noexcept
{
    return m == StereoMode::MidSide ? "M/S" : "L/R";
}

const char* deltaListenName (DeltaListen d) noexcept
{
    switch (d)
    {
        case DeltaListen::Off:      return "Off";
        case DeltaListen::Downward: return "Gate+Exp";
        case DeltaListen::Limiter:  return "Limiter";
        case DeltaListen::Total:    return "All";
        case DeltaListen::Count:    break;
    }
    return "Off";
}

} // namespace zygote::dsp

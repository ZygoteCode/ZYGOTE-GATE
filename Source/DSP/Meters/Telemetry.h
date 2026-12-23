#pragma once

#include <array>

namespace zygote::dsp
{
/** Per-sample telemetry written by ZscaProcessor when a telemetry buffer is supplied (offline
    renderer and measurement harness). Gains are in dB (<= 0 for attenuation); channel 0 when the
    channels differ. */
enum TelemetryColumn : int
{
    kTelGateGain = 0,     // dB, gate contribution
    kTelExpanderGain,     // dB, expander contribution
    kTelDownwardGain,     // dB, coordinated gate + expander gain applied
    kTelLimiterGr,        // dB (>= 0), limiter gain reduction
    kTelGateState,        // 0 closed, 1 opening, 2 open, 3 hold, 4 tail, 5 closing
    kTelFloor,            // dBFS, noise-floor estimate
    kTelFloorConfidence,  // 0..1
    kTelActivity,         // 0 / 1
    kTelTail,             // 0..1 tail confidence
    kTelOpenLevel,        // dBFS, gate opening detector (link-blended)
    kTelCloseLevel,       // dBFS, gate closing detector (link-blended)
    kTelExpanderLevel,    // dBFS, expander detector
    kTelLimiterDemand,    // dB, raw limiter demand
    kTelTransientness,    // 0..1
    kTelDecaySlope,       // dB/s
    kTelBandSnr,          // dB, largest band excess over its floor
    kTelBreathCue,        // 0..1 breath-like content (section 4.3)
    kTelConsonantCue,     // 0..1 high-frequency onset (section 4.3)
    kTelGateThreshold,    // dBFS, effective open threshold (Adaptive: floor + offset)
    kTelHarmonicity,      // 0..1 (section 4.4)
    kTelStationary,       // s, time the level has been stationary (floor tracker)
    kTelVoice,            // 0..1 voice evidence (Voice Focus)
    kTelVoicing,          // 0..1 fast periodicity of the mid band
    kTelNeuralVoice,      // 0..1 probability of a voice (neural gate)
    kTelNumColumns
};

inline constexpr std::array<const char*, kTelNumColumns> kTelemetryNames {
    "gate_gain", "expander_gain", "downward_gain", "limiter_gr", "gate_state", "floor", "floor_confidence",
    "activity", "tail", "open_level", "close_level", "expander_level", "limiter_demand", "transientness",
    "decay_slope", "band_snr", "breath_cue", "consonant_cue", "gate_threshold", "harmonicity", "stationary_s",
    "voice", "voicing", "neural_voice"
};

/** Block summary for meters (filled by every process() call; plain data, no atomics). */
struct BlockTelemetry
{
    static constexpr int kChannels = 8;
    float inputPeak[kChannels]  {};
    float outputPeak[kChannels] {};
    float outputTruePeak = 0.0f;   // linear, largest of both channels
    float inputRmsDb  = -120.0f;
    float outputRmsDb = -120.0f;
    float gateGrMax     = 0.0f;    // dB (>= 0)
    float expanderGrMax = 0.0f;
    float expanderBoostMax = 0.0f; // dB (>= 0), upward expansion
    float downwardGrMax = 0.0f;
    float limiterGrMax  = 0.0f;
    int   gateState     = 0;       // last sample, channel 0
    float holdProgress  = 0.0f;
    float floorDb       = -120.0f;
    float floorConfidence = 0.0f;
    bool  floorLearning = true;     // the floor estimate is still being acquired
    float tail          = 0.0f;
    float transientness = 0.0f;
    float gateOpenDb    = -120.0f; // detector levels (for threshold displays)
    float expanderLevelDb = -120.0f;
    float chatter       = 0.0f;    // gate short re-open cycles per second (>= 3: chattering)
    float gateThresholdDb = -50.0f;// effective open threshold (Adaptive: floor + offset)
    bool  active        = false;
    long  safetyClamps  = 0;       // cumulative limiter safety interventions
    long  ceilingOvers  = 0;       // cumulative output samples above the ceiling (verification)
    bool  neuralActive  = false;    // the neural gate runs
    float neuralVoice   = 0.0f;     // 0..1 probability of a voice in the sound that leaves it
    float neuralBreath  = 0.0f;     // 0..1 probability of a breath
    std::array<float, 32> neuralGainDb {}; // dB (<= 0), gains of its bands
};

} // namespace zygote::dsp

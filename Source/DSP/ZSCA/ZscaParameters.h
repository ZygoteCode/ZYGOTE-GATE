#pragma once

#include <cstdint>

namespace zygote::dsp
{
/** Operating modes. Each mode is a processing *strategy* (internal constants of the analysis,
    tail-preservation, floor-tracking and limiter engines; docs/DSP_MATHEMATICS.md section 10),
    not merely a set of user-parameter values. */
enum class ZscaMode : std::uint8_t
{
    VocalCleanup = 0,
    Podcast,
    Broadcast,
    Singing,
    Streaming,
    Instrumental,
    TransientControl,
    Transparent,
    Count
};
inline constexpr int kNumModes = static_cast<int> (ZscaMode::Count);

/** Level detector used by the gate and by the expander.
      Peak   - sample peak with instantaneous attack and a short release (dBFS);
      Rms    - mean-square power, AES17 scale (a full-scale sine reads 0 dBFS);
      Hybrid - decisions to open on the peak level, decisions to close on the RMS level. */
enum class DetectorMode : std::uint8_t
{
    Peak = 0,
    Rms,
    Hybrid,
    Count
};

/** Expander curve family. Custom uses ratio and knee as set; Gentle/Moderate/Aggressive are fixed
    documented curves; Adaptive derives threshold and ratio from the tracked noise floor. */
enum class ExpanderCharacter : std::uint8_t
{
    Custom = 0,
    Gentle,
    Moderate,
    Aggressive,
    Adaptive,
    Count
};

/** Noise-floor estimate used by Dynamic Floor Management (and by the gate's floor target).
      Auto   - tracked continuously, frozen during signal activity;
      Hold   - frozen at the current estimate;
      Manual - the value of floorValueDb. */
enum class FloorMode : std::uint8_t
{
    Auto = 0,
    Hold,
    Manual,
    Count
};

enum class SidechainSource : std::uint8_t
{
    Internal = 0,
    External,
    Count
};

/** How the downward gains of gate and expander are combined (docs/DSP_MATHEMATICS.md section 8).
      Coordinated - the deeper of the two attenuations applies, tail preservation relieves both;
      Serial      - classic chain: attenuations add in dB (product of linear gains). */
enum class Coordination : std::uint8_t
{
    Coordinated = 0,
    Serial,
    Count
};

/** Oversampling factor of the limiter's true-peak detector and soft clipper: 1 << index. */
enum class Oversampling : std::uint8_t
{
    X1 = 0,
    X2,
    X4,
    X8,
    Count
};

/** Latency topology (docs/DSP_MATHEMATICS.md section 9).
      Standard - gate lookahead + limiter latency; the limiter keeps a constant latency whether true
                 peak is on or off;
      Compact  - sample-peak limiter sharing the gate lookahead: latency max(La, W + 2 K_os) instead
                 of their sum;
      Zero     - no lookahead anywhere, sample peak, 1x: zero latency;
      CompactTp - Compact with true-peak detection and verification: max(La, W + 2 K_os + K_tp)
                 + K_v + W_v (appended last, so the stored indices of the other modes are unchanged). */
enum class LatencyMode : std::uint8_t
{
    Standard = 0,
    Compact,
    Zero,
    CompactTp,
    Count
};

/** Limiter release character. Mode uses the strategy of the operating mode; the others override
    the release hold and the fast/slow release factors (docs/DSP_MATHEMATICS.md section 7.5). */
enum class ReleaseStyle : std::uint8_t
{
    Mode = 0,
    Clean,
    Smooth,
    Punchy,
    Dense,
    Count
};

/** Gate function: Gate attenuates below the threshold; Duck is the inverse (the signal is attenuated
    by the range while the key, typically an external sidechain, is above the threshold). */
enum class GateFunction : std::uint8_t
{
    Gate = 0,
    Duck,
    Count
};

/** Gate threshold: Absolute (dBFS) or Adaptive (open threshold = tracked noise floor + offset). */
enum class ThresholdMode : std::uint8_t
{
    Absolute = 0,
    Adaptive,
    Count
};

/** Expander direction: Downward (attenuates below the threshold) or Upward (boosts above it, up to
    the range, at most 12 dB: dynamics restoration, transient emphasis). */
enum class ExpanderMode : std::uint8_t
{
    Downward = 0,
    Upward,
    Count
};

/** Stereo detection: L/R (left and right, linked by Stereo Link) or M/S (mid and side are detected
    and gated separately, linked by Stereo Link; stereo buses only). */
enum class StereoMode : std::uint8_t
{
    LeftRight = 0,
    MidSide,
    Count
};

/** Delta listen: hear what the processing removes (time-aligned difference signals). */
enum class DeltaListen : std::uint8_t
{
    Off = 0,
    Downward, // what the gate and the expander remove
    Limiter,  // what the limiter (and soft clipper) remove
    Total,    // everything
    Count
};

/** The neural gate in front of the other modules (docs/NEURAL_DESIGN.md); without an installed model it stays off. */
enum class NeuralMode : std::uint8_t
{
    Off = 0, // the network does not run, every sample passes untouched
    Live,    // gates of 32 bands behind a minimum-phase filter: no latency, or up to 10.7 ms of look-ahead
    Studio,  // a gate for every spectral line: 42.7 or 85.3 ms
    Count
};

const char* neuralModeName (NeuralMode) noexcept;
const char* modeName (ZscaMode) noexcept;
const char* detectorName (DetectorMode) noexcept;
const char* expanderCharacterName (ExpanderCharacter) noexcept;
const char* floorModeName (FloorMode) noexcept;
const char* sidechainSourceName (SidechainSource) noexcept;
const char* coordinationName (Coordination) noexcept;
const char* oversamplingName (Oversampling) noexcept;
const char* latencyModeName (LatencyMode) noexcept;
const char* releaseStyleName (ReleaseStyle) noexcept;
const char* gateFunctionName (GateFunction) noexcept;
const char* thresholdModeName (ThresholdMode) noexcept;
const char* expanderModeName (ExpanderMode) noexcept;
const char* stereoModeName (StereoMode) noexcept;
const char* deltaListenName (DeltaListen) noexcept;
inline int oversamplingFactor (Oversampling o) noexcept { return 1 << static_cast<int> (o); }

/** User-facing parameters in natural units (always honoured exactly). */
struct GateParameters
{
    bool enabled          = true;
    double thresholdDb    = -50.0;  // open threshold, dBFS (detector scale)
    double rangeDb        = 40.0;   // attenuation when closed (0 = no gating)
    double attackMs       = 1.0;    // duration of the opening ramp
    double holdMs         = 60.0;
    double releaseMs      = 150.0;  // duration of the closing ramp
    double hysteresisDb   = 6.0;    // close threshold = threshold - hysteresis
    double floorDb        = -120.0; // residual-noise target (dBFS); -120 = off
    DetectorMode detector = DetectorMode::Hybrid;
    double preservation   = 0.5;    // 0..1, Vocal Tail Preservation amount
    double breath         = 0.0;    // 0..1, keeps breath-like content above the floor
    GateFunction function = GateFunction::Gate;
    ThresholdMode thresholdMode = ThresholdMode::Absolute;
    double floorOffsetDb  = 18.0;   // Adaptive: open threshold above the tracked floor
    double voiceFocus     = 0.0;    // 0..1, Voice Focus: the threshold follows voicing (0 = level only)
};

struct ExpanderParameters
{
    bool enabled                = false;
    double thresholdDb          = -45.0;
    double ratio                = 2.0;  // 1..10 (downward, R:1 below threshold)
    double kneeDb               = 6.0;
    double attackMs             = 3.0;  // gain recovery when the level rises
    double releaseMs            = 120.0;// gain decrease when the level falls
    double rangeDb              = 20.0; // maximum attenuation
    DetectorMode detector       = DetectorMode::Rms;
    ExpanderCharacter character = ExpanderCharacter::Custom;
    double floorOffsetDb        = 10.0; // Adaptive: threshold above the tracked floor
    double adaptiveRelease      = 0.5;  // 0..1, release lengthening on coherent tails
    ExpanderMode direction      = ExpanderMode::Downward;
};

struct LimiterParameters
{
    bool enabled              = true;
    double inputDb            = 0.0;   // drive into the limiter
    double thresholdDb        = -1.0;  // start of soft limiting (clamped to the ceiling)
    double ceilingDb          = -1.0;  // maximum output peak (sample or true peak)
    double releaseMs          = 60.0;
    double lookaheadMs        = 1.5;   // attack window
    bool truePeak             = true;
    Oversampling oversampling = Oversampling::X1; // true-peak detection is at least 4x anyway
    double softClip           = 0.0;   // 0..1, pre-limiter soft clipper amount
    double transient          = 0.5;   // 0..1, transient-aware trajectory amount
    double link               = 1.0;   // 0..1, stereo link of the limiter
    bool tpGuard              = true;  // true-peak band guard (low-pass above the audio band, LimiterEngine::tpBandFor; true-peak modes only)
    ReleaseStyle releaseStyle = ReleaseStyle::Mode;
};

struct NeuralParameters
{
    NeuralMode mode      = NeuralMode::Off;
    int lookahead        = 0;     // LIVE: 0..4 = 0, 1.3, 2.7, 5.3, 10.7 ms
    int quality          = 0;     // STUDIO: 0 = 42.7 ms, 1 = 85.3 ms
    double rangeDb       = 18.0;  // attenuation of a closed gate
    double sensitivityDb = 0.0;   // > 0: the gates open more easily (moves every threshold by so many decibels)
    double underVoice    = 1.0;   // 1: noise is reduced also while somebody speaks; 0: only in the pauses
    double breath        = 1.0;   // 1: breaths belong to the voice; 0: they are attenuated by the range
};

struct ZscaParameters
{
    ZscaMode mode               = ZscaMode::VocalCleanup;
    double inputGainDb          = 0.0;
    double outputGainDb         = 0.0;
    double stereoLink           = 1.0;   // 0..1, gate/expander detection link
    StereoMode stereoMode       = StereoMode::LeftRight;
    bool bypass                 = false;
    SidechainSource sidechain   = SidechainSource::Internal;
    double sidechainHpfHz       = 20.0;  // 20 = off
    double sidechainLpfHz       = 20000.0; // 20000 = off
    bool sidechainListen        = false;
    double sidechainBellHz      = 2500.0; // key EQ (peaking) centre
    double sidechainBellDb      = 0.0;    // key EQ gain, 0 = off
    double sidechainBellQ       = 1.0;
    double lookaheadMs          = 1.0;   // gate/expander lookahead
    Coordination coordination   = Coordination::Coordinated;
    FloorMode floorMode         = FloorMode::Auto;
    double floorValueDb         = -70.0; // Manual floor
    LatencyMode latencyMode     = LatencyMode::Standard;
    bool fixedLatency           = false; // report the largest possible latency, always
    bool outputSafe             = true;  // positive output gain is applied before the limiter
    DeltaListen deltaListen     = DeltaListen::Off;
    bool loudnessMatch          = false; // bypass is matched to the processed loudness (10 s gated)

    GateParameters gate;
    ExpanderParameters expander;
    LimiterParameters limiter;
    NeuralParameters neural;

    /** Measurement switches (offline renderer only, never exposed in the plugin): they turn new
        detectors off so that their effect can be measured against the previous behaviour. */
    struct Diagnostics
    {
        bool consonantCue = true;      // false: no high-frequency onset cue
        bool spectralBreathCue = true; // false: v0.1 breath relief S(L_close - F; 6, 12)
        double voiceReliefDb = -1.0;   // >= 0 overrides the Voice Focus relief (tuning)
        double voiceRaiseDb = -1.0;    // >= 0 overrides the Voice Focus raise (tuning)
    } diagnostics;
};

} // namespace zygote::dsp

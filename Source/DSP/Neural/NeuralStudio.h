#pragma once

#include "DSP/Neural/NeuralNet.h"

namespace zygote::dsp
{
/** What the user asks of the gates: applied to every answer of the network in the same way in LIVE and STUDIO. */
struct GateWish
{
    float least = 0.0f;  // gain of a closed gate (linear)
    float shift = 0.0f;  // added to the log-odds: more open (> 0) or stricter (< 0)
    float extra = 1.0f;  // gain of an open gate (breaths that are not wanted)

    /** Gain of a gate that is shut: an attenuated breath does not add to the range. */
    [[nodiscard]] float shut() const noexcept { return std::min (least, extra); }
};

/** STUDIO: a gate for every line of a transform of 32 ms, up to 8 kHz, and for the bands above; with a short complex filter where a gate is
    half open (docs/NEURAL_DESIGN.md section 5; ML/zgml/model.py, Fine). The network listens to the mean of the channels, every channel gets
    the same gates. Latency: 1536 samples of the window plus what the trunk hears in advance. */
class NeuralStudio
{
public:
    void prepare (std::shared_ptr<const NeuralModel> m, double sampleRate, int maxChannels);
    void reset() noexcept;
    [[nodiscard]] int hop() const noexcept { return neural::kFineHop * R; }
    [[nodiscard]] int latency (int option) const noexcept { return (neural::kFineWindow + neural::kStudioAhead[option]) * R; }

    /** Every 512 R samples, right after the trunk and the blocks of STUDIO took a step. mono and channels: the newest 1536 R samples, newest last. The sound that is
        finished by this call lies in output (channel), 512 R samples. whole: the window holds no digital silence; the trackers of the lines
        sleep through frames that do, and get their floors back afterwards (FloorMemory). */
    void tick (const float* mono, const float* const* channels, int count, const NeuralNet& net, int option, const GateWish& wish, bool whole = true) noexcept;
    [[nodiscard]] const float* output (int channel) const noexcept { return done[(std::size_t) channel].data(); }
    /** Log-odds of the lines of the last answered frame (tests, display). */
    [[nodiscard]] const float* lineOdds() const noexcept { return odds.data(); }
    /** Levels of the trackers of the lines (lines x 4; tests). */
    [[nodiscard]] const float* lineLevels() const noexcept { return tracks.data(); }
    /** Gains of the bands of that frame, natural logarithms, for gates that close completely (display). */
    [[nodiscard]] const std::array<float, neural::kBands>& bandGains() const noexcept { return bands; }

private:
    struct Spectrum
    {
        std::vector<float> re, im;
    };
    static constexpr int kKept = 8; // frames in store: the newest, up to 5 ahead of the answered one, and its predecessor
    void analyse (const float* sound, Spectrum& s) noexcept;
    void levels (int slot) noexcept;
    [[nodiscard]] int slot (int back) const noexcept { return (newest + kKept - back) % kKept; }

    std::shared_ptr<const NeuralModel> model;
    int R = 1, lines = 0, newest = 0, frames = 0, needed = 0;
    float power = 1.0f;
    bool begun = false;
    RealFft fft;
    BandShares shares;
    std::vector<float> window, work, odds, share, gain, exponent; // per line: log-odds, share of the voice, its power that is the gain
    std::array<float, neural::kBands> bands {};
    std::vector<Spectrum> mono;                    // kept
    std::vector<std::vector<Spectrum>> spectra;    // channels x kept
    std::vector<std::vector<float>> level;         // kept x (lines + around)
    std::vector<float> tracks, taps;               // lines x tracks; 18 x lines
    FloorMemory floors;
    std::array<bool, kKept> wholes {};             // which frames in store are free of digital silence
    bool slept = false;
    int age = 0;                                   // frames since the trackers began
    std::vector<std::vector<float>> tail, done;    // channels
    std::vector<float> yr, yi;
};

} // namespace zygote::dsp

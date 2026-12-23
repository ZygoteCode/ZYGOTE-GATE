#pragma once

#include "DSP/Neural/NeuralStudio.h"
#include "DSP/Neural/ShapeFilter.h"
#include "DSP/ZSCA/ZscaParameters.h"

namespace zygote::dsp
{
using NeuralSettings = NeuralParameters;

/** The neural gate in front of the gate, the expander and the limiter: a stage of its own with its own latency (docs/NEURAL_DESIGN.md).

    One trunk serves both modes, so its memory of voice and noise survives a change of mode or latency. The work follows a sample counter, not
    the blocks of the host. In digital silence the network sleeps and keeps what it knows; after a silence the level of windows that are not yet
    full is corrected. No allocation and no lock after prepare(); setModel() belongs to the message thread, before prepare(). */
class NeuralStage
{
public:
    void setModel (std::shared_ptr<const NeuralModel> m) { model = std::move (m); }
    [[nodiscard]] bool hasModel() const noexcept { return model != nullptr; }
    [[nodiscard]] const NeuralModel* getModel() const noexcept { return model.get(); }

    void prepare (double sampleRate, int maxChannels);
    void reset() noexcept;

    /** Latency of these settings in samples (0 without a model). */
    [[nodiscard]] int latencyFor (const NeuralSettings& s) const noexcept;
    [[nodiscard]] int maxLatency() const noexcept { return (neural::kFineWindow + neural::kStudioAhead[neural::kStudioOptions - 1]) * R; }

    /** New settings. A change of mode, look-ahead or quality changes the latency: call restart() at a moment when the output is silent. */
    void set (const NeuralSettings& s) noexcept;
    /** Empties the delay lines (not the memory of the network). */
    void restart() noexcept;
    /** The transport stopped, or the gate was off for a while: no sound of the old position may come out any more. What the network knows about
        voice and noise stays. */
    void flush() noexcept;

    /** One sample of every channel, in place. */
    void process (double* v, int channels) noexcept;

    /** Probabilities (0..1) that a voice sounds and that it is a breath, for the sound that leaves the stage now; voiceSoon(): the highest
        one from there to the newest sound, so that somebody who is about to speak is known in advance. */
    [[nodiscard]] float voice() const noexcept { return voiceNow; }
    [[nodiscard]] float voiceSoon() const noexcept { return voiceAhead; }
    [[nodiscard]] float breath() const noexcept { return breathNow; }
    /** Gains of the bands applied last, natural logarithms (display). */
    [[nodiscard]] const std::array<float, neural::kBands>& bandGains() const noexcept { return logGain; }
    [[nodiscard]] bool isRunning() const noexcept { return model != nullptr && settings.mode != NeuralMode::Off; }

    /** Tests: the network starts after so many hops, with full windows and at full effect, and STUDIO with the first frame that lies wholly
        in the sound: the state of a training scene. */
    void beginAfter (int skippedHops) noexcept
    {
        skip = skippedHops;
        skipStudio = (neural::kFineWindow + neural::kHop) / neural::kHop - 1;
        ease = 1.0;
    }
    [[nodiscard]] const NeuralNet& network() const noexcept { return net; }
    [[nodiscard]] const NeuralStudio& studioStage() const noexcept { return studio; }

private:
    void hop (int channels) noexcept;

    std::shared_ptr<const NeuralModel> model;
    NeuralSettings settings;
    int R = 1, hopSize = neural::kHop, window = 0;
    NeuralNet net;
    NeuralStudio studio;
    ShapeFilter filter;
    std::vector<float> mono;                       // doubled ring: the newest `window` samples are contiguous
    std::vector<std::vector<float>> sound;         // the same for every channel (STUDIO)
    std::vector<const float*> pointers;
    int at = 0, inHop = 0, hops = 0, filled = 0, given = 0, skip = 0, skipStudio = 0, sinceWork = 0;
    float loudest = 0.0f;
    double together = 0.0, apart = 0.0;            // energy of the mean, mean energy of the channels, during a hop
    bool firstOnly = false;                        // the channels cancel each other: listen to the first one
    double ease = 0.0, easeStep = 0.0;             // a network that has just been switched on comes in slowly
    static constexpr int kPast = 64;               // hops of history of the probabilities (STUDIO: up to 32)
    std::array<float, kPast> voices {}, breaths {};
    float voiceNow = 0.0f, voiceAhead = 0.0f, breathNow = 0.0f, smooth = 0.0f;
    std::array<float, neural::kBands> logGain {};
    GateWish wish;
};

} // namespace zygote::dsp

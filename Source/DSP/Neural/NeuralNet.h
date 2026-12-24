#pragma once

#include "DSP/Neural/Fft.h"
#include "DSP/Neural/NeuralModel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace zygote::dsp
{
/** Band layout shared by the front end, the filter of LIVE and the lines of STUDIO: how a line of a transform is divided between its two
    nearest bands (ML/zgml/front.py, shares()). */
struct BandShares
{
    std::vector<int> band;   // lower band of every line
    std::vector<float> up;   // share of the band above it

    void prepare (int size, double fs);
    static std::array<double, neural::kBands> centres();
};

/** Noise floors that survive an edit. A clip that fades out takes every floor with it: floors fall within moments and need ten seconds to rise,
    and the noise of the next clip would pass for a voice. So the highest value of the two seconds of sound before a digital silence is kept, and
    for two seconds of sound after it no floor lies below that, or below the level of the moment if that is lower. */
class FloorMemory
{
public:
    void prepare (std::size_t count, double stepsPerSecond)
    {
        every = std::max (1, (int) std::lround (0.25 * stepsPerSecond));
        length = (int) std::lround (2.0 * stepsPerSecond);
        for (auto& r : ring)
            r.assign (count, kNothing);
        kept.assign (count, kNothing);
        reset();
    }

    void reset() noexcept
    {
        for (auto& r : ring)
            std::fill (r.begin(), r.end(), kNothing);
        at = wait = left = 0;
    }

    /** After every step with the present values. */
    void note (const float* h) noexcept
    {
        left = std::max (0, left - 1);
        if (--wait > 0)
            return;
        wait = every;
        at = (at + 1) % ring.size();
        std::copy (h, h + ring[at].size(), ring[at].begin());
    }

    /** Sound returns after a digital silence. */
    void wake() noexcept
    {
        for (std::size_t i = 0; i < kept.size(); ++i)
        {
            float m = kNothing;
            for (const auto& r : ring)
                m = std::max (m, r[i]);
            kept[i] = m;
        }
        left = length;
    }

    /** What a floor may not lie below now; far below everything while nothing is to be given back. */
    [[nodiscard]] float least (std::size_t i, float level) const noexcept { return left > 0 ? std::min (kept[i], level) : kNothing; }
    [[nodiscard]] bool active() const noexcept { return left > 0; }

private:
    static constexpr float kNothing = -1000.0f;
    std::array<std::vector<float>, 8> ring; // a value every quarter of a second
    std::vector<float> kept;
    std::size_t at = 0;
    int every = 1, length = 1, wait = 0, left = 0;
};

/** The network at work (docs/NEURAL_DESIGN.md): front end, trunk and the gates of LIVE. Call hop() every 128 samples (at 48 kHz) with the
    newest samples; on every second call the trunk takes a step, and on every fourth the blocks of STUDIO, if it runs. All memory is
    allocated in prepare(). */
class NeuralNet
{
public:
    void prepare (std::shared_ptr<const NeuralModel> m, double sampleRate);
    void reset() noexcept;
    [[nodiscard]] bool ready() const noexcept { return model != nullptr; }
    [[nodiscard]] const NeuralModel* weights() const noexcept { return model.get(); }
    /** Lengths are those of 48 kHz times this (1, 2 or 4). */
    [[nodiscard]] int factor() const noexcept { return R; }
    [[nodiscard]] static int factorFor (double sampleRate) noexcept { return std::clamp ((int) std::lround (sampleRate / 48000.0), 1, 4) == 3 ? 4 : std::clamp ((int) std::lround (sampleRate / 48000.0), 1, 4); }
    /** The rate that every table of the network is made for: 48 kHz times the factor, whatever the true one is. A sound of 44.1 kHz is heard as one of
        48 kHz that runs 8.8 % faster, as many voices did in training (scenes.py, varied()), and gets the very same gates. Bands and periods in true
        hertz would contradict the lines, which are counted: at the sixth harmonic of a voice by half a harmonic, which no training has shown. */
    [[nodiscard]] static double nominalRate (double sampleRate) noexcept { return 48000.0 * factorFor (sampleRate); }

    /** sound: the newest 1024 R samples, newest last. filled: how many of the newest ones follow a digital silence (or a start); the level of a
        window that is not yet full is corrected for the part that is missing. At a start the network begins anew with every step until the first
        window is full, as in training: a noise floor that begins with a bad guess takes many seconds to recover. trunk: whether the trunk takes a
        step now; deep: whether the blocks of STUDIO follow it. spread: a network whose gates use the thresholds of the step before
        (NeuralModel::late) needs the new ones only at the next step; the caller then does the work in between with advance(). */
    void hop (const float* sound, int filled, bool trunk, bool deep = false, bool spread = false) noexcept;
    /** A small part of the step that is under way (nothing, if none is). Every pace() samples is often enough to be ready for the next one; what
        should be missing then is done at once. */
    void advance() noexcept
    {
        if (pending && ! done)
            done = slice();
    }
    [[nodiscard]] int pace() const noexcept { return every; }
    /** STUDIO begins, or begins again: its blocks forget what they heard before. */
    void restartDeep() noexcept { deepBegun = false; }

    /** Log-odds of the 32 gates of LIVE after the newest hop, for a look-ahead of neural::kLiveHops[head] hops. */
    [[nodiscard]] const float* odds (int head) const noexcept { return gates.data() + (std::size_t) (head * neural::kBands); }
    /** Log-odds of: a voice sounds; it is a breath. */
    [[nodiscard]] const std::array<float, 8>& voice() const noexcept { return presence; }
    /** Trunk output (tokens x channels), that of the blocks of STUDIO, levels of all trackers (bands x references). */
    [[nodiscard]] const float* tokens() const noexcept { return trunkTokens.data(); }
    [[nodiscard]] const float* deepTokens() const noexcept { return deepest.data(); }
    [[nodiscard]] const float* levels() const noexcept { return refs.data(); }
    [[nodiscard]] const float* bandLevels() const noexcept { return level.data(); }
    [[nodiscard]] const float* sideInputs() const noexcept { return side.data(); }

private:
    void beginStep() noexcept;                                                      // trackers, and what enters the blocks
    bool slice() noexcept;                                                          // a twelfth of a block; true after the last one
    void finishStep() noexcept;                                                     // the outputs
    void deepStep() noexcept;                                                       // the blocks of STUDIO
    void part (const NeuralModel::Block& b, float* cells, bool start, int phase, int from, int to) noexcept;
    void turn (std::size_t between) noexcept; // the channels of the bands, scaled by the whole-spectrum tokens (as they lie in y)
    void unitTokens() noexcept; // y = x with every token at unit power

    std::shared_ptr<const NeuralModel> model;
    int R = 1, C = 0;
    RealFft longFft, shortFft, pitchFft;                                            // pitch: twice the length, so that no lag folds back
    BandShares longShares, shortShares;
    std::vector<float> longWindow, shortWindow, longTail, shortTail; // tails: energy of the newest n samples of the windows, per hop
    std::array<float, neural::kBands> quickShare {}, quickLong {};
    float longPower = 1.0f, shortPower = 1.0f;
    std::vector<float> work, re, im, power, pitchRe, pitchIm, correlation;
    std::vector<int> lagEdge, nearFirst;
    std::vector<int> late;                                                          // bands x options
    std::array<std::array<float, neural::kBands>, 5> quick {};                      // levels of the last hops, newest at `newest`
    int newest = 0;
    std::array<float, neural::kBands + 8> level {};
    std::vector<float> side, sideHidden, wide;
    std::vector<float> tracks, steered;                                             // (bands + 1) x tracks; blocks x bands x steered
    FloorMemory trackFloors, steeredFloors;
    int heard = 0;                                                                  // `filled` of the last hop
    float total = 0.0f;
    std::vector<float> x, y, gv, cell, hidden, inner, loudness;
    std::vector<float> trunkTokens, deepest;
    std::vector<float> refs;
    std::array<std::vector<float>, 2> out;                                          // bands x outputs of the live head, of the last two steps
    std::array<std::array<float, neural::kBands>, 2> reference {};
    int latest = 0, inUse = 0;                                                      // which of them is the newest, and which one sets the gates
    static constexpr int kPhases = 4, kParts = 3;                                   // of a block
    int atBlock = 0, atPhase = 0, atPart = 0, every = 1;
    int age = 0;                                                                    // steps since the start, up to kYoung
    float share = 0.0f;                                                             // the least part of an innovation that a young tracker takes
    bool pending = false, done = false, fresh = false;                              // a step is under way; its blocks are done; it is a start
    std::vector<float> gates;
    std::array<float, 8> presence {};
    bool begun = false, trunkBegun = false, settled = false, gatesBegun = false, deepBegun = false; // settled: began with a full window
};

} // namespace zygote::dsp

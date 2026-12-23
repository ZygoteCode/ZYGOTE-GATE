#pragma once

#include "DSP/Neural/Fft.h"
#include "DSP/Neural/NeuralModel.h"

#include <array>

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

/** The network at work (docs/NEURAL_DESIGN.md): front end, trunk and the gates of LIVE. Call hop() every 128 samples (at 48 kHz) with the
    newest samples; on every second call the trunk takes a step. All memory is allocated in prepare(). */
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

    /** sound: the newest 1024 R samples, newest last. filled: how many of the newest ones follow a digital silence (or a start); the level of a
        window that is not yet full is corrected for the part that is missing. trunk: whether the trunk takes a step now. */
    void hop (const float* sound, int filled, bool trunk) noexcept;

    /** Log-odds of the 32 gates of LIVE after the newest hop, for a look-ahead of neural::kLiveHops[option] hops. */
    [[nodiscard]] const float* odds (int option) const noexcept { return gates.data() + (std::size_t) (option * neural::kBands); }
    /** Log-odds of: a voice sounds; it is a breath. */
    [[nodiscard]] const std::array<float, 8>& voice() const noexcept { return presence; }
    /** Trunk output (tokens x channels), levels of all trackers (bands x references). */
    [[nodiscard]] const float* tokens() const noexcept { return y.data(); }
    [[nodiscard]] const float* levels() const noexcept { return refs.data(); }
    [[nodiscard]] const float* bandLevels() const noexcept { return level.data(); }
    [[nodiscard]] const float* sideInputs() const noexcept { return side.data(); }

private:
    void step (int filled) noexcept;
    void block (const NeuralModel::Block& b, float* cells, bool start) noexcept;
    void unitTokens() noexcept; // y = x with every token at unit power

    std::shared_ptr<const NeuralModel> model;
    int R = 1, C = 0;
    double fs = 48000.0;
    RealFft longFft, shortFft;
    BandShares longShares, shortShares;
    std::vector<float> longWindow, shortWindow, longTail, shortTail; // tails: energy of the newest n samples of the windows, per hop
    std::array<float, neural::kBands> quickShare {}, quickLong {};
    float longPower = 1.0f, shortPower = 1.0f;
    std::vector<float> work, re, im, power, powerS, correlation;
    std::vector<int> lagEdge;
    std::vector<int> late;                                                          // bands x options
    std::array<std::array<float, neural::kBands>, 5> quick {};                      // levels of the last hops, newest at `newest`
    int newest = 0;
    std::array<float, neural::kBands + 8> level {};
    std::vector<float> side, sideHidden, wide;
    std::vector<float> tracks, steered;                                             // (bands + 1) x tracks; blocks x bands x steered
    float total = 0.0f;
    std::vector<float> x, y, gv, cell, hidden, inner;
    std::vector<float> refs;
    std::vector<float> out;                                                         // bands x outputs of the live head
    std::array<float, neural::kBands> reference {};
    std::vector<float> gates;
    std::array<float, 8> presence {};
    bool begun = false, trunkBegun = false, gatesBegun = false;
};

} // namespace zygote::dsp

#pragma once

#include "DSP/Neural/NeuralMath.h"

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace zygote::dsp
{
/** Constants of the network's front end (ML/zgml/front.py, model.py) at 44.1 / 48 kHz; at higher rates the lengths are multiplied. */
namespace neural
{
    inline constexpr int kHop = 128, kLong = 1024, kShort = 256, kFall = 64;
    inline constexpr int kBands = 32, kWide = 4, kTokens = kBands + kWide;
    inline constexpr int kLines = 128, kSmooth = 8, kLags = 48, kLagLow = 60, kLagHigh = 640;
    inline constexpr int kNear = 8;                                      // lines of the long spectrum that a band sees around its centre
    inline constexpr int kTracks = 8, kSteered = 4, kMaxChannels = 128, kMaxBlocks = 8;
    inline constexpr float kReach = 4.0f;                                // decibels: how far an innovation may turn the speed of a level tracker
    inline constexpr int kYoung = 24;                                    // steps in which a tracker is at least the mean of all it has heard
    inline constexpr float kFallLow = -1.0f, kFallHigh = 4.0f;           // the same for the gates, in log-odds: a gate with far to fall must not wait
    inline constexpr int kLiveHeads = 4;
    inline constexpr int kLiveHops[kLiveHeads] = { 0, 1, 2, 4 };         // what the live gates of the network hear in advance, in hops

    /** What the user can choose in LIVE: the delay in samples, and the two gates of the network whose mean sets the filter. Half a hop has no
        gates of its own: it lies between those of none and one. Its 1.3 ms let the filter keep the phase of a voice (docs, section 6). */
    struct LiveOption
    {
        int delay, early, late;
    };
    inline constexpr int kLiveOptions = 5;
    inline constexpr LiveOption kLive[kLiveOptions] = { { 0, 0, 0 }, { 64, 0, 1 }, { 128, 1, 1 }, { 256, 2, 2 }, { 512, 3, 3 } };
    inline constexpr int kFineSize = 2048, kFineWindow = 1536, kFineHop = 512, kFineLines = 342, kFineAround = 5;
    inline constexpr int kFineTracks = 4, kFineContext = 12, kFineInputs = kFineTracks + 6 + kFineContext, kFineInner = 32, kFineOutputs = 19;
    inline constexpr int kStudioOptions = 2;
    inline constexpr int kStudioAhead[kStudioOptions] = { 512, 2560 };   // samples heard beyond the end of the answered frame
    inline constexpr float kNeper = 0.230258509299404568f;               // ln (10) / 10

    /** Weights of a dense layer in panels of 32 (and 8) outputs; outputs are padded to a multiple of 8. */
    struct Dense
    {
        int inputs = 0, outputs = 0, width = 0;
        std::vector<float> w, bias;

        /** weight (input, output) from a functor. */
        template <typename F>
        void fill (int in, int out, F&& weight)
        {
            inputs = in;
            outputs = out;
            width = (out + 7) & ~7;
            w.assign ((std::size_t) (in * width), 0.0f);
            bias.assign ((std::size_t) width, 0.0f);
            int at = 0;
            for (int o = 0; o < width;)
            {
                const int n = width - o >= 32 ? 32 : 8;
                for (int i = 0; i < in; ++i)
                    for (int k = 0; k < n && o + k < out; ++k)
                        w[(std::size_t) (at + i * n + k)] = weight (i, o + k);
                at += in * n;
                o += n;
            }
        }

        /** y (width numbers) += x W. */
        void add (const float* x, float* y) const noexcept
        {
            const float* p = w.data();
            int o = 0;
            for (; width - o >= 32; o += 32, p += inputs * 32)
                combine32 (x, p, 32, inputs, y + o);
            for (; o < width; o += 8, p += inputs * 8)
                combine8 (x, p, 8, inputs, y + o);
        }

        /** y = x W + bias. */
        void apply (const float* x, float* y) const noexcept
        {
            std::memcpy (y, bias.data(), sizeof (float) * (std::size_t) width);
            add (x, y);
        }
    };
} // namespace neural

/** Reader for the files written by ML/zgml/export.py: four letters, a JSON header, tensors of 32-bit floats, a hash over all of it. */
struct TensorFile
{
    struct Tensor
    {
        std::vector<int> shape;
        const float* data = nullptr;
        [[nodiscard]] std::size_t count() const noexcept;
    };
    std::string head;
    std::vector<float> values;
    std::map<std::string, Tensor> tensors;

    /** False, and a reason, if anything about the data is wrong. */
    bool read (const void* data, std::size_t size, const char* magic, std::string& error);
};

/** The weights of the network (.zgn, written by ML/zgml/export.py). Immutable after loading and shared by all instances. */
class NeuralModel
{
public:
    /** Reads a model from memory. Null, and a reason, if anything about it is wrong. Allocates: never on the audio thread. */
    static std::shared_ptr<const NeuralModel> read (const void* data, std::size_t size, std::string& error);

    struct Block
    {
        neural::Dense time, timeOut, tokens, tokensOut;      // Wi, Wo, M1 (+ m), M2
        std::vector<float> across, acrossBias, acrossOut;    // A1 (hidden x tokens), a, A2 (tokens x hidden)
        std::vector<float> rate, kappa;                      // g0 and kappa of the cells
    };

    int channels = 0, across = 0, inner = 0, references = 0;
    int depth = 0;                                           // blocks of the trunk; those after them serve STUDIO alone, on every second step
    int late = 0;                                            // 1: the thresholds of LIVE come from the step before the newest
    std::vector<float> trackRate, trackKappa;                // (bands + 1) x tracks
    neural::Dense enter, side1, side2, live, studio, presence;
    std::vector<float> place;                                // tokens x channels
    std::vector<float> near;                                 // bands x kNear x channels, or empty
    std::vector<Block> blocks;
    std::vector<neural::Dense> volume;                       // between two blocks: the whole-spectrum tokens scale the channels (or empty)
    std::vector<std::vector<float>> scale, shift;            // bands x channels
    std::vector<neural::Dense> steer, back;
    std::vector<std::vector<float>> steerRate, steerKappa;   // bands x steered
    std::vector<float> liveBias, studioBias, fall;           // bands x outputs; bands x look-aheads
    std::vector<float> exponent;                             // bands x (look-aheads + 1): gain = share of the voice ^ exponent; the last: STUDIO
    neural::Dense fineSteer, fineContext, fine1, fine2, fine3;
    std::vector<float> fineRate, fineKappa;                  // bands x fine tracks
    std::string id, about;                                   // name, and the whole header
};

} // namespace zygote::dsp

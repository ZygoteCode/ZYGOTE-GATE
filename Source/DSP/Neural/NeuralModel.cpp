#include "DSP/Neural/NeuralModel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace zygote::dsp
{
namespace
{
    std::uint64_t hashOf (const unsigned char* p, std::size_t n)
    {
        std::uint64_t h = 14695981039346656037ull;
        for (std::size_t i = 0; i < n; ++i)
            h = (h ^ p[i]) * 1099511628211ull;
        return h;
    }

    int numberAfter (const std::string& s, const std::string& key, int fallback)
    {
        const auto at = s.find ("\"" + key + "\":");
        return at == std::string::npos ? fallback : std::atoi (s.c_str() + at + key.size() + 3);
    }

    std::string textAfter (const std::string& s, const std::string& key)
    {
        const auto at = s.find ("\"" + key + "\":\"");
        if (at == std::string::npos)
            return {};
        const auto from = at + key.size() + 4;
        return s.substr (from, s.find ('"', from) - from);
    }
} // namespace

std::size_t TensorFile::Tensor::count() const noexcept
{
    std::size_t n = 1;
    for (int s : shape)
        n *= (std::size_t) s;
    return n;
}

bool TensorFile::read (const void* source, std::size_t size, const char* magic, std::string& error)
{
    const auto* bytes = static_cast<const unsigned char*> (source);
    const auto fail = [&error] (const char* why) { error = why; return false; };
    if (bytes == nullptr || size < 24 || std::memcmp (bytes, magic, 4) != 0)
        return fail ("not a model of ZYGOTE GATE");
    std::uint64_t stored = 0;
    std::memcpy (&stored, bytes + size - 8, 8);
    if (stored != hashOf (bytes, size - 8))
        return fail ("the model is damaged");
    std::int32_t length = 0;
    std::memcpy (&length, bytes + 4, 4);
    if (length <= 0 || (std::size_t) length + 16 > size)
        return fail ("the header of the model is damaged");
    head.assign (reinterpret_cast<const char*> (bytes + 8), (std::size_t) length);
    values.resize ((size - 16 - (std::size_t) length) / 4);
    std::memcpy (values.data(), bytes + 8 + length, values.size() * 4);
    if (! std::all_of (values.begin(), values.end(), [] (float v) { return std::isfinite (v); }))
        return fail ("the model contains numbers that are none");
    std::size_t at = 0;
    for (auto p = head.find ("\"tensors\":"); (p = head.find ("{\"name\":\"", p)) != std::string::npos; ++p)
    {
        const auto from = p + 9, to = head.find ('"', from);
        Tensor t;
        for (auto q = head.find ('[', to) + 1; q < head.size() && head[q - 1] != ']'; ++q)
        {
            char* end = nullptr;
            t.shape.push_back ((int) std::strtol (head.c_str() + q, &end, 10));
            q = (std::size_t) (end - head.c_str());
        }
        for (int s : t.shape)
            if (s < 0 || s > 1 << 20)
                return fail ("the header of the model is damaged");
        if (t.shape.size() > 4 || t.count() > values.size() || at + t.count() > values.size())
            return fail ("the model is shorter than its header says");
        t.data = values.data() + at;
        at += t.count();
        tensors[head.substr (from, to - from)] = t;
    }
    return at == values.size() ? true : fail ("the model is longer than its header says");
}

std::shared_ptr<const NeuralModel> NeuralModel::read (const void* source, std::size_t size, std::string& error)
{
    using namespace neural;
    const auto fail = [&error] (std::string why) { error = std::move (why); return std::shared_ptr<const NeuralModel>(); };
    TensorFile file;
    if (! file.read (source, size, "ZGN2", error))
        return {};
    const auto& head = file.head;
    const auto& all = file.tensors;

    auto m = std::make_shared<NeuralModel>();
    m->id = textAfter (head, "id");
    m->about = head;
    m->channels = numberAfter (head, "channels", 0);
    m->across = numberAfter (head, "across", 0);
    m->inner = numberAfter (head, "inner", 0);
    m->depth = numberAfter (head, "blocks", 0);
    m->late = numberAfter (head, "late", 0);
    const int C = m->channels, depth = std::min (m->depth, 1000), deep = std::min (numberAfter (head, "studio", 0), 1000), count = depth + deep;
    const bool volume = numberAfter (head, "volume", 0) != 0, near = numberAfter (head, "near", 0) != 0;
    if (C < 32 || C > kMaxChannels || C % 32 != 0 || depth < 1 || depth > kMaxBlocks || deep < 0 || deep > kMaxBlocks || count > kMaxBlocks || m->inner < 8 || m->inner % 8 != 0 || m->inner > 512 || m->across < 1 || m->across > 256
        || m->late < 0 || m->late > 1 || numberAfter (head, "bands", 0) != kBands || numberAfter (head, "tracks", 0) != kTracks || numberAfter (head, "steered", 0) != kSteered)
        return fail ("this version cannot run a network of this size");
    m->references = kTracks + kSteered * (depth - 1);

    std::string missing;
    const auto tensor = [&] (const std::string& name, std::vector<int> shape) -> const float*
    {
        const auto t = all.find (name);
        if (t == all.end() || t->second.shape != shape)
        {
            missing += (missing.empty() ? "" : ", ") + name;
            return nullptr;
        }
        return t->second.data;
    };
    const auto numbers = [&] (const std::string& name, std::vector<int> shape)
    {
        const auto* d = tensor (name, shape);
        std::size_t n = 1;
        for (int s : shape)
            n *= (std::size_t) s;
        return d == nullptr ? std::vector<float>() : std::vector<float> (d, d + n);
    };
    // matrices of the blocks are stored as inputs x outputs, those of the layers around them as outputs x inputs
    const auto matrix = [&] (Dense& d, const std::string& name, int in, int out, const std::string& bias = {})
    {
        if (const auto* w = tensor (name, { in, out }))
            d.fill (in, out, [&] (int i, int o) { return w[i * out + o]; });
        if (! bias.empty())
            if (const auto* b = tensor (bias, { out }); b != nullptr && ! d.bias.empty())
                std::copy (b, b + out, d.bias.begin());
    };
    const auto layer = [&] (Dense& d, const std::string& name, int in, int out, bool withBias)
    {
        if (const auto* w = tensor (name + ".weight", { out, in }))
            d.fill (in, out, [&] (int i, int o) { return w[o * in + i]; });
        if (withBias)
            if (const auto* b = tensor (name + ".bias", { out }); b != nullptr && ! d.bias.empty())
                std::copy (b, b + out, d.bias.begin());
    };

    m->trackRate = numbers ("g", { kBands + 1, kTracks });
    m->trackKappa = numbers ("kappa", { kBands + 1, kTracks });
    layer (m->enter, "enter", kTracks + 3, C, false);
    layer (m->side1, "side1", kLines + kLags + kTracks + 1, 64, true);
    layer (m->side2, "side2", 64, kWide * C, true);
    m->place = numbers ("place", { kTokens, C });
    if (near)
        m->near = numbers ("near", { kBands, kNear, C });
    m->blocks.resize ((std::size_t) count);
    for (int i = 0; i < count; ++i)
    {
        auto& b = m->blocks[(std::size_t) i];
        const auto name = "blocks." + std::to_string (i) + ".";
        matrix (b.time, name + "Wi", C, 2 * C);
        b.rate = numbers (name + "g0", { C });
        b.kappa = numbers (name + "kappa", { C });
        matrix (b.timeOut, name + "Wo", C, C);
        const auto a1 = numbers (name + "A1", { kTokens, m->across }), a2 = numbers (name + "A2", { m->across, kTokens });
        b.acrossBias = numbers (name + "a", { m->across });
        if (! a1.empty() && ! a2.empty())
        {
            b.across.resize (a1.size());
            b.acrossOut.resize (a2.size());
            for (int f = 0; f < kTokens; ++f)
                for (int h = 0; h < m->across; ++h)
                {
                    b.across[(std::size_t) (h * kTokens + f)] = a1[(std::size_t) (f * m->across + h)];
                    b.acrossOut[(std::size_t) (f * m->across + h)] = a2[(std::size_t) (h * kTokens + f)];
                }
        }
        matrix (b.tokens, name + "M1", C, m->inner, name + "m");
        matrix (b.tokensOut, name + "M2", m->inner, C);
    }
    m->volume.resize (volume ? (std::size_t) (count - 1) : 0);
    for (int i = 0; volume && i + 1 < count; ++i)
    {
        const auto n = std::to_string (i);
        layer (m->volume[(std::size_t) i], "volume." + n, kWide * C, C, true);
        m->scale.push_back (numbers ("scale." + n, { kBands, C }));
        m->shift.push_back (numbers ("shift." + n, { kBands, C }));
    }
    m->steer.resize ((std::size_t) (depth - 1));
    m->back.resize ((std::size_t) (depth - 1));
    for (int i = 0; i + 1 < depth; ++i)
    {
        const auto n = std::to_string (i);
        layer (m->steer[(std::size_t) i], "steer." + n, C, kSteered, false);
        layer (m->back[(std::size_t) i], "back." + n, kSteered, C, false);
        m->steerRate.push_back (numbers ("sg." + n, { kBands, kSteered }));
        m->steerKappa.push_back (numbers ("sk." + n, { kBands, kSteered }));
    }
    const int r = m->references, live = r + 3 * kLiveHeads, studio = r + 2 * kStudioOptions;
    layer (m->live, "live", C, live, false);
    m->liveBias = numbers ("live0", { kBands, live });
    layer (m->studio, "studio", C, studio, false);
    m->studioBias = numbers ("studio0", { kBands, studio });
    m->fall = numbers ("fall", { kBands * kLiveHeads, 1 });
    m->exponent = numbers ("power", { kBands, kLiveHeads + 1 });
    for (float& p : m->exponent)
        p = 0.5f * std::exp (std::clamp (p, -1.5f, 1.2f));
    layer (m->presence, "presence", kWide * C, 2, true);
    layer (m->fineSteer, "fine.steer", C, kFineTracks, true);
    layer (m->fineContext, "fine.context", C, kFineContext, true);
    m->fineRate = numbers ("fine.g", { kBands, kFineTracks });
    m->fineKappa = numbers ("fine.kappa", { kBands, kFineTracks });
    layer (m->fine1, "fine.f1", kFineInputs, kFineInner, true);
    layer (m->fine2, "fine.f2", kFineInner, kFineInner, true);
    layer (m->fine3, "fine.f3", kFineInner, kFineOutputs, true);
    if (! missing.empty())
        return fail ("the model lacks: " + missing);
    return m;
}

} // namespace zygote::dsp

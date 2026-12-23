// zygate_render - offline renderer driven by the Python measurement harness.
//
//   zygate_render --in in.wav --out out.wav [--proc zsca|gate|expander|limiter-simple|limiter-lookahead]
//                 [--set key=value ...] [--telemetry tel.npy] [--sidechain key.wav]
//                 [--block N | --random-blocks SEED]
//
// The telemetry .npy holds one row per sample; a sidecar <telemetry>.json lists the columns, the
// processor, the full settings, the latency and the DSP engine version, so every report is
// traceable. Output files include the processor latency (the harness compensates it).

#include "DSP/Baselines/Baselines.h"
#include "DSP/Core/DspInfo.h"
#include "DSP/ZSCA/ZscaProcessor.h"
#include "DSP/ZSCA/ZscaStrategy.h"
#include "WavFile.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace zygote;

namespace
{
struct Options
{
    std::string in, out, proc = "zsca", telemetry, sidechain, telColumns, neuralModel;
    std::vector<std::pair<std::string, std::string>> sets;
    int block = 512;
    bool randomBlocks = false;
    unsigned seed = 0;
};

void usage()
{
    std::fprintf (stderr,
                  "zygate_render (DSP %s)\n"
                  "usage: zygate_render --in in.wav --out out.wav [--proc zsca|gate|expander|limiter-simple|limiter-lookahead]\n"
                  "                     [--set key=value ...] [--telemetry tel.npy] [--tel-columns a,b,...]\n"
                  "                     [--neural-model net.zgn] [--sidechain key.wav] [--block N | --random-blocks SEED]\n",
                  dsp::DspInfo::versionString());
}

bool parse (int argc, char** argv, Options& o)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return (i + 1 < argc) ? std::string (argv[++i]) : std::string(); };
        if (a == "--in") o.in = next();
        else if (a == "--out") o.out = next();
        else if (a == "--proc") o.proc = next();
        else if (a == "--telemetry") o.telemetry = next();
        else if (a == "--tel-columns") o.telColumns = next();
        else if (a == "--sidechain") o.sidechain = next();
        else if (a == "--neural-model") o.neuralModel = next();
        else if (a == "--block") o.block = std::max (1, std::atoi (next().c_str()));
        else if (a == "--random-blocks") { o.randomBlocks = true; o.seed = (unsigned) std::strtoul (next().c_str(), nullptr, 10); }
        else if (a == "--set")
        {
            const std::string kv = next();
            const auto eq = kv.find ('=');
            if (eq == std::string::npos) return false;
            o.sets.emplace_back (kv.substr (0, eq), kv.substr (eq + 1));
        }
        else if (a == "--help" || a == "-h") return false;
        else { std::fprintf (stderr, "unknown argument: %s\n", a.c_str()); return false; }
    }
    return ! o.in.empty() && ! o.out.empty();
}

template <typename E>
bool parseChoice (const std::string& v, E count, const char* (*nameOf) (E), E& out)
{
    for (int i = 0; i < static_cast<int> (count); ++i)
        if (v == nameOf (static_cast<E> (i)) || v == std::to_string (i))
        {
            out = static_cast<E> (i);
            return true;
        }
    return false;
}

bool toBool (const std::string& v) { return v == "1" || v == "true" || v == "on"; }

bool configureZsca (const Options& o, dsp::ZscaParameters& p, std::string& error)
{
    using namespace dsp;
    for (const auto& [k, v] : o.sets)
        if (k == "defaults")
        {
            ZscaMode m {};
            if (! parseChoice (v, ZscaMode::Count, modeName, m)) { error = "unknown mode " + v; return false; }
            p = modeDefaults (m);
        }

    const std::map<std::string, double*> numbers {
        { "inputGain", &p.inputGainDb }, { "outputGain", &p.outputGainDb }, { "link", &p.stereoLink },
        { "hpf", &p.sidechainHpfHz }, { "lpf", &p.sidechainLpfHz }, { "lookahead", &p.lookaheadMs },
        { "floorValue", &p.floorValueDb }, { "bell.freq", &p.sidechainBellHz }, { "bell.gain", &p.sidechainBellDb },
        { "bell.q", &p.sidechainBellQ }, { "gate.offset", &p.gate.floorOffsetDb }, { "gate.voice", &p.gate.voiceFocus },
        { "diag.voiceRelief", &p.diagnostics.voiceReliefDb }, { "diag.voiceRaise", &p.diagnostics.voiceRaiseDb },
        { "gate.threshold", &p.gate.thresholdDb }, { "gate.range", &p.gate.rangeDb }, { "gate.attack", &p.gate.attackMs },
        { "gate.hold", &p.gate.holdMs }, { "gate.release", &p.gate.releaseMs }, { "gate.hysteresis", &p.gate.hysteresisDb },
        { "gate.floor", &p.gate.floorDb }, { "gate.preserve", &p.gate.preservation }, { "gate.breath", &p.gate.breath },
        { "exp.threshold", &p.expander.thresholdDb }, { "exp.ratio", &p.expander.ratio }, { "exp.knee", &p.expander.kneeDb },
        { "exp.attack", &p.expander.attackMs }, { "exp.release", &p.expander.releaseMs }, { "exp.range", &p.expander.rangeDb },
        { "exp.floorOffset", &p.expander.floorOffsetDb }, { "exp.adaptiveRelease", &p.expander.adaptiveRelease },
        { "lim.input", &p.limiter.inputDb }, { "lim.threshold", &p.limiter.thresholdDb }, { "lim.ceiling", &p.limiter.ceilingDb },
        { "lim.release", &p.limiter.releaseMs }, { "lim.lookahead", &p.limiter.lookaheadMs }, { "lim.softClip", &p.limiter.softClip },
        { "lim.transient", &p.limiter.transient }, { "lim.link", &p.limiter.link },
        { "neural.range", &p.neural.rangeDb }, { "neural.sensitivity", &p.neural.sensitivityDb },
        { "neural.underVoice", &p.neural.underVoice }, { "neural.breath", &p.neural.breath } };
    const std::map<std::string, bool*> flags {
        { "bypass", &p.bypass }, { "listen", &p.sidechainListen }, { "gate.on", &p.gate.enabled },
        { "exp.on", &p.expander.enabled }, { "lim.on", &p.limiter.enabled }, { "lim.truePeak", &p.limiter.truePeak },
        { "lim.tpGuard", &p.limiter.tpGuard }, { "fixedLatency", &p.fixedLatency }, { "outputSafe", &p.outputSafe },
        { "loudnessMatch", &p.loudnessMatch }, { "diag.consonantCue", &p.diagnostics.consonantCue }, { "diag.spectralBreathCue", &p.diagnostics.spectralBreathCue } };

    for (const auto& [k, v] : o.sets)
    {
        if (k == "defaults")
            continue;
        if (auto f = numbers.find (k); f != numbers.end()) { *f->second = std::strtod (v.c_str(), nullptr); continue; }
        if (auto f = flags.find (k); f != flags.end()) { *f->second = toBool (v); continue; }
        bool ok = true;
        if (k == "mode") ok = parseChoice (v, ZscaMode::Count, modeName, p.mode);
        else if (k == "coordination") ok = parseChoice (v, Coordination::Count, coordinationName, p.coordination);
        else if (k == "floorMode") ok = parseChoice (v, FloorMode::Count, floorModeName, p.floorMode);
        else if (k == "sidechain") ok = parseChoice (v, SidechainSource::Count, sidechainSourceName, p.sidechain);
        else if (k == "gate.detector") ok = parseChoice (v, DetectorMode::Count, detectorName, p.gate.detector);
        else if (k == "exp.detector") ok = parseChoice (v, DetectorMode::Count, detectorName, p.expander.detector);
        else if (k == "exp.character") ok = parseChoice (v, ExpanderCharacter::Count, expanderCharacterName, p.expander.character);
        else if (k == "lim.os") ok = parseChoice (v, Oversampling::Count, oversamplingName, p.limiter.oversampling);
        else if (k == "lim.releaseStyle") ok = parseChoice (v, ReleaseStyle::Count, releaseStyleName, p.limiter.releaseStyle);
        else if (k == "latencyMode") ok = parseChoice (v, LatencyMode::Count, latencyModeName, p.latencyMode);
        else if (k == "delta") ok = parseChoice (v, DeltaListen::Count, deltaListenName, p.deltaListen);
        else if (k == "stereoMode") ok = parseChoice (v, StereoMode::Count, stereoModeName, p.stereoMode);
        else if (k == "exp.mode") ok = parseChoice (v, ExpanderMode::Count, expanderModeName, p.expander.direction);
        else if (k == "gate.function") ok = parseChoice (v, GateFunction::Count, gateFunctionName, p.gate.function);
        else if (k == "gate.thresholdMode") ok = parseChoice (v, ThresholdMode::Count, thresholdModeName, p.gate.thresholdMode);
        else if (k == "neural.mode") ok = parseChoice (v, NeuralMode::Count, neuralModeName, p.neural.mode);
        else if (k == "neural.lookahead") p.neural.lookahead = std::atoi (v.c_str());
        else if (k == "neural.quality") p.neural.quality = std::atoi (v.c_str());
        else { error = "unknown ZSCA setting " + k; return false; }
        if (! ok) { error = "bad value for " + k + ": " + v; return false; }
    }
    return true;
}

std::string zscaJson (const dsp::ZscaParameters& p)
{
    using namespace dsp;
    std::ostringstream j;
    const auto& g = p.gate;
    const auto& e = p.expander;
    const auto& l = p.limiter;
    j << "{\"mode\":\"" << modeName (p.mode) << "\",\"inputGain\":" << p.inputGainDb << ",\"outputGain\":" << p.outputGainDb
      << ",\"link\":" << p.stereoLink << ",\"hpf\":" << p.sidechainHpfHz << ",\"lpf\":" << p.sidechainLpfHz
      << ",\"lookahead\":" << p.lookaheadMs << ",\"coordination\":\"" << coordinationName (p.coordination)
      << "\",\"floorMode\":\"" << floorModeName (p.floorMode) << "\",\"floorValue\":" << p.floorValueDb
      << ",\"gate\":{\"on\":" << g.enabled << ",\"threshold\":" << g.thresholdDb << ",\"range\":" << g.rangeDb
      << ",\"attack\":" << g.attackMs << ",\"hold\":" << g.holdMs << ",\"release\":" << g.releaseMs
      << ",\"hysteresis\":" << g.hysteresisDb << ",\"floor\":" << g.floorDb << ",\"detector\":\"" << detectorName (g.detector)
      << "\",\"preserve\":" << g.preservation << ",\"breath\":" << g.breath << "}"
      << ",\"expander\":{\"on\":" << e.enabled << ",\"threshold\":" << e.thresholdDb << ",\"ratio\":" << e.ratio
      << ",\"knee\":" << e.kneeDb << ",\"attack\":" << e.attackMs << ",\"release\":" << e.releaseMs << ",\"range\":" << e.rangeDb
      << ",\"detector\":\"" << detectorName (e.detector) << "\",\"character\":\"" << expanderCharacterName (e.character)
      << "\",\"floorOffset\":" << e.floorOffsetDb << ",\"adaptiveRelease\":" << e.adaptiveRelease << "}"
      << ",\"limiter\":{\"on\":" << l.enabled << ",\"input\":" << l.inputDb << ",\"threshold\":" << l.thresholdDb
      << ",\"ceiling\":" << l.ceilingDb << ",\"release\":" << l.releaseMs << ",\"lookahead\":" << l.lookaheadMs
      << ",\"truePeak\":" << l.truePeak << ",\"os\":\"" << oversamplingName (l.oversampling) << "\",\"softClip\":" << l.softClip
      << ",\"transient\":" << l.transient << ",\"link\":" << l.link << "}}";
    return j.str();
}

void forEachBlock (int total, const Options& o, const std::function<void (int, int)>& fn)
{
    std::mt19937 rng (o.seed);
    std::uniform_int_distribution<int> dist (1, 2048);
    for (int offset = 0; offset < total;)
    {
        const int len = std::min (total - offset, o.randomBlocks ? dist (rng) : o.block);
        fn (offset, len);
        offset += len;
    }
}

int fail (const std::string& e)
{
    std::fprintf (stderr, "error: %s\n", e.c_str());
    return 1;
}
} // namespace

int main (int argc, char** argv)
{
    Options o;
    if (! parse (argc, argv, o))
    {
        usage();
        return 2;
    }
    tools::AudioData audio, key;
    std::string error;
    if (! tools::readWav (o.in, audio, error))
        return fail (error);
    if (! o.sidechain.empty() && ! tools::readWav (o.sidechain, key, error))
        return fail (error);
    const int numCh = std::min (audio.numChannels(), dsp::ZscaProcessor::kMaxChannels);
    const int total = audio.numSamples();
    std::vector<float*> ptrs ((std::size_t) numCh);
    std::vector<const float*> keyPtrs ((std::size_t) std::max (1, key.numChannels()));

    if (o.proc == "zsca")
    {
        dsp::ZscaParameters params;
        if (! configureZsca (o, params, error))
            return fail (error);
        dsp::ZscaProcessor zsca;
        if (! o.neuralModel.empty())
        {
            std::ifstream file (o.neuralModel, std::ios::binary);
            const std::vector<char> bytes { std::istreambuf_iterator<char> (file), std::istreambuf_iterator<char>() };
            auto model = dsp::NeuralModel::read (bytes.data(), bytes.size(), error);
            if (model == nullptr)
                return fail (o.neuralModel + ": " + error);
            zsca.setNeuralModel (std::move (model));
        }
        zsca.setParameters (params);
        zsca.prepare (audio.sampleRate, 4096, numCh);
        // Telemetry: all columns, or only those named by --tel-columns (long renders stay small).
        std::vector<int> cols;
        if (! o.telColumns.empty())
        {
            std::stringstream list (o.telColumns);
            std::string name;
            while (std::getline (list, name, ','))
                for (int c = 0; c < dsp::kTelNumColumns; ++c)
                    if (name == dsp::kTelemetryNames[(std::size_t) c])
                        cols.push_back (c);
            if (cols.empty())
                return fail ("--tel-columns names no known column");
        }
        else
        {
            for (int c = 0; c < dsp::kTelNumColumns; ++c)
                cols.push_back (c);
        }
        const std::size_t k = cols.size();
        std::vector<float> tel (o.telemetry.empty() ? 0 : (std::size_t) total * k, 0.0f);
        std::vector<float> blockTel ((std::size_t) std::max (8192, o.block) * dsp::kTelNumColumns, 0.0f);
        forEachBlock (total, o, [&] (int offset, int len) {
            for (int c = 0; c < numCh; ++c)
                ptrs[(std::size_t) c] = audio.channels[(std::size_t) c].data() + offset;
            int numKey = 0;
            if (key.numChannels() > 0 && offset + len <= key.numSamples())
            {
                numKey = std::min (key.numChannels(), dsp::ZscaProcessor::kMaxChannels);
                for (int c = 0; c < numKey; ++c)
                    keyPtrs[(std::size_t) c] = key.channels[(std::size_t) c].data() + offset;
            }
            zsca.process (ptrs.data(), numCh, numKey > 0 ? keyPtrs.data() : nullptr, numKey, len,
                          o.telemetry.empty() ? nullptr : blockTel.data());
            if (! o.telemetry.empty())
                for (int i = 0; i < len; ++i)
                    for (std::size_t j = 0; j < k; ++j)
                        tel[((std::size_t) offset + (std::size_t) i) * k + j] = blockTel[(std::size_t) i * dsp::kTelNumColumns + (std::size_t) cols[j]];
        });
        if (! tools::writeWavFloat32 (o.out, audio, error))
            return fail (error);
        if (! o.telemetry.empty())
        {
            if (! tools::writeNpyFloat32 (o.telemetry, tel, total, (int) k, error))
                return fail (error);
            std::ofstream meta (o.telemetry + ".json");
            meta << "{\"dsp_version\":\"" << dsp::DspInfo::versionString() << "\",\"processor\":\"zsca\",\"sample_rate\":"
                 << audio.sampleRate << ",\"latency\":" << zsca.getLatencySamples() << ",\"safety_clamps\":"
                 << zsca.getBlockTelemetry().safetyClamps << ",\"lufs_integrated\":" << zsca.getLoudness().integrated
                 << ",\"lufs_short_term\":" << zsca.getLoudness().shortTerm << ",\"columns\":[";
            for (std::size_t j = 0; j < k; ++j)
                meta << (j ? "," : "") << "\"" << dsp::kTelemetryNames[(std::size_t) cols[j]] << "\"";
            meta << "],\"settings\":" << zscaJson (params) << "}\n";
        }
        return 0;
    }

    // Conventional baselines (gain telemetry in dB, one column).
    std::vector<float> gain ((std::size_t) total, 0.0f);
    std::map<std::string, double> s;
    for (const auto& [k, v] : o.sets)
        s[k] = std::strtod (v.c_str(), nullptr);
    auto get = [&s] (const char* k, double d) { auto it = s.find (k); return it != s.end() ? it->second : d; };
    int latency = 0;
    std::ostringstream settings;
    std::function<void (float* const*, int, int, float*)> run;
    dsp::BaselineGate gate;
    dsp::BaselineExpander expander;
    dsp::BaselineLimiter limiter;
    if (o.proc == "gate")
    {
        dsp::BaselineGate::Settings g;
        g.thresholdDb = get ("threshold", g.thresholdDb);
        g.hysteresisDb = get ("hysteresis", g.hysteresisDb);
        g.rangeDb = get ("range", g.rangeDb);
        g.attackMs = get ("attack", g.attackMs);
        g.holdMs = get ("hold", g.holdMs);
        g.releaseMs = get ("release", g.releaseMs);
        g.rms = get ("rms", 0.0) != 0.0;
        g.detectorReleaseMs = get ("detRelease", g.detectorReleaseMs);
        gate.setSettings (g);
        gate.prepare (audio.sampleRate);
        run = [&] (float* const* ch, int n, int len, float* gd) { gate.process (ch, n, len, gd); };
        settings << "{\"threshold\":" << g.thresholdDb << ",\"hysteresis\":" << g.hysteresisDb << ",\"range\":" << g.rangeDb
                 << ",\"attack\":" << g.attackMs << ",\"hold\":" << g.holdMs << ",\"release\":" << g.releaseMs
                 << ",\"rms\":" << g.rms << "}";
    }
    else if (o.proc == "expander")
    {
        dsp::BaselineExpander::Settings e;
        e.thresholdDb = get ("threshold", e.thresholdDb);
        e.ratio = get ("ratio", e.ratio);
        e.kneeDb = get ("knee", e.kneeDb);
        e.rangeDb = get ("range", e.rangeDb);
        e.attackMs = get ("attack", e.attackMs);
        e.releaseMs = get ("release", e.releaseMs);
        e.rmsMs = get ("rms", e.rmsMs);
        expander.setSettings (e);
        expander.prepare (audio.sampleRate);
        run = [&] (float* const* ch, int n, int len, float* gd) { expander.process (ch, n, len, gd); };
        settings << "{\"threshold\":" << e.thresholdDb << ",\"ratio\":" << e.ratio << ",\"knee\":" << e.kneeDb
                 << ",\"range\":" << e.rangeDb << ",\"attack\":" << e.attackMs << ",\"release\":" << e.releaseMs << "}";
    }
    else if (o.proc == "limiter-simple" || o.proc == "limiter-lookahead")
    {
        dsp::BaselineLimiter::Settings l;
        l.type = o.proc == "limiter-simple" ? dsp::BaselineLimiter::Type::Simple : dsp::BaselineLimiter::Type::Lookahead;
        l.ceilingDb = get ("ceiling", l.ceilingDb);
        l.attackMs = get ("attack", l.attackMs);
        l.releaseMs = get ("release", l.releaseMs);
        l.lookaheadMs = get ("lookahead", l.lookaheadMs);
        limiter.setSettings (l);
        limiter.prepare (audio.sampleRate);
        latency = limiter.latencySamples();
        run = [&] (float* const* ch, int n, int len, float* gd) { limiter.process (ch, n, len, gd); };
        settings << "{\"ceiling\":" << l.ceilingDb << ",\"attack\":" << l.attackMs << ",\"release\":" << l.releaseMs
                 << ",\"lookahead\":" << l.lookaheadMs << "}";
    }
    else
    {
        return fail ("unknown processor " + o.proc);
    }

    forEachBlock (total, o, [&] (int offset, int len) {
        for (int c = 0; c < numCh; ++c)
            ptrs[(std::size_t) c] = audio.channels[(std::size_t) c].data() + offset;
        run (ptrs.data(), numCh, len, gain.data() + offset);
    });
    if (! tools::writeWavFloat32 (o.out, audio, error))
        return fail (error);
    if (! o.telemetry.empty())
    {
        if (! tools::writeNpyFloat32 (o.telemetry, gain, total, 1, error))
            return fail (error);
        std::ofstream meta (o.telemetry + ".json");
        meta << "{\"dsp_version\":\"" << dsp::DspInfo::versionString() << "\",\"processor\":\"" << o.proc
             << "\",\"sample_rate\":" << audio.sampleRate << ",\"latency\":" << latency
             << ",\"columns\":[\"gain_db\"],\"settings\":" << settings.str() << "}\n";
    }
    return 0;
}

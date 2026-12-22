// zygate_host: loads any VST3 through JUCE's VST3 host, sets parameters by name, renders a WAV file
// offline (latency compensated) and measures the processing time. Used by the competitor comparison
// (Analysis/Python/run_competitor_comparison.py): every plug-in, ZYGOTE GATE included, goes through
// the same host, the same files and the same block size.
//
//   zygate_host --scan   <file.vst3>                        plug-in types in the file (JSON)
//   zygate_host --params <file.vst3> [--name N]             parameters, texts at several values (JSON)
//   zygate_host --render <file.vst3> [--name N] --in a.wav --out b.wav [--json meta.json]
//               [--set "Param=text"]... [--setn "Param=0.5"]... [--block 512] [--repeats 3]
//               [--warmup 1.0] [--tail 0.5] [--offline]
//
// --set looks the parameter up by its name (exact, then case-insensitive, then contained) and finds
// the normalised value whose text matches: the plug-in's own text conversion first, then a search
// over the normalised range (numbers compared numerically, choices by text). The texts actually set
// are written to the JSON, so every comparison documents its settings.
#include <juce_audio_processors/juce_audio_processors.h>

#include "../RenderTool/WavFile.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <optional>
#include <vector>

namespace
{
struct Args
{
    juce::String mode, plugin, name, in, out, json;
    int block = 512, repeats = 1;
    double warmupS = 1.0, tailS = 0.5;
    bool offline = false;
    std::vector<std::pair<juce::String, juce::String>> sets;
    std::vector<std::pair<juce::String, double>> setsNormalised;
};

[[noreturn]] void fail (const juce::String& message)
{
    std::cerr << "zygate_host: " << message << std::endl;
    std::exit (2);
}

Args parse (int argc, char** argv)
{
    Args a;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String k (argv[i]);
        auto next = [&]() -> juce::String
        {
            if (i + 1 >= argc)
                fail ("missing value after " + k);
            return juce::String::fromUTF8 (argv[++i]);
        };
        if (k == "--scan" || k == "--params" || k == "--render")
        {
            a.mode = k.substring (2);
            a.plugin = next();
        }
        else if (k == "--name")    a.name = next();
        else if (k == "--in")      a.in = next();
        else if (k == "--out")     a.out = next();
        else if (k == "--json")    a.json = next();
        else if (k == "--block")   a.block = std::clamp (next().getIntValue(), 16, 8192);
        else if (k == "--repeats") a.repeats = std::clamp (next().getIntValue(), 1, 50);
        else if (k == "--warmup")  a.warmupS = std::max (0.0, next().getDoubleValue());
        else if (k == "--tail")    a.tailS = std::max (0.0, next().getDoubleValue());
        else if (k == "--offline") a.offline = true;
        else if (k == "--set" || k == "--setn")
        {
            const auto kv = next();
            const int eq = kv.lastIndexOfChar ('=');
            if (eq <= 0)
                fail ("expected Name=value after " + k);
            if (k == "--set")
                a.sets.emplace_back (kv.substring (0, eq).trim(), kv.substring (eq + 1).trim());
            else
                a.setsNormalised.emplace_back (kv.substring (0, eq).trim(), kv.substring (eq + 1).getDoubleValue());
        }
        else
            fail ("unknown argument " + k);
    }
    if (a.mode.isEmpty())
        fail ("use --scan, --params or --render");
    return a;
}

/** First number in a text ("-1.00 dB", "1.5 ms", "100 %"); handles the Unicode minus. */
std::optional<double> leadingNumber (juce::String t)
{
    t = t.replace (juce::String::charToString ((juce::juce_wchar) 0x2212), "-").trim();
    if (t.containsChar (',') && ! t.containsChar ('.'))
        t = t.replaceCharacter (',', '.'); // decimal comma (some plug-ins follow the system locale)
    const auto lower = t.toLowerCase();
    const auto infinity = juce::String::charToString ((juce::juce_wchar) 0x221e);
    if (lower.startsWith ("-inf") || lower.startsWith ("-" + infinity))
        return -1.0e9;
    if (lower.startsWith ("inf") || lower.startsWith ("+inf"))
        return 1.0e9;
    int start = -1;
    for (int i = 0; i < t.length(); ++i)
    {
        const auto c = t[i];
        if (juce::CharacterFunctions::isDigit (c)
            || ((c == '-' || c == '+' || c == '.') && i + 1 < t.length() && juce::CharacterFunctions::isDigit (t[i + 1])))
        {
            start = i;
            break;
        }
    }
    if (start < 0)
        return std::nullopt;
    int end = start + 1;
    while (end < t.length() && (juce::CharacterFunctions::isDigit (t[end]) || t[end] == '.'))
        ++end;
    // thousands separators are not used by the plug-ins measured here
    double v = t.substring (start, end).getDoubleValue();
    // a "k" right after the number (e.g. "1.5k", "1.5 kHz") scales by 1000
    const auto rest = t.substring (end).trimStart();
    if (rest.startsWithChar ('k') && ! rest.startsWithIgnoreCase ("kbps"))
        v *= 1000.0;
    return v;
}

juce::AudioProcessorParameter* findParameter (juce::AudioPluginInstance& p, const juce::String& name)
{
    auto& params = p.getParameters();
    for (auto* q : params)
        if (q->getName (256) == name)
            return q;
    for (auto* q : params)
        if (q->getName (256).equalsIgnoreCase (name))
            return q;
    for (auto* q : params)
        if (q->getName (256).containsIgnoreCase (name))
            return q;
    return nullptr;
}

bool textMatches (const juce::String& have, const juce::String& want)
{
    const auto h = have.trim(), w = want.trim();
    if (h.equalsIgnoreCase (w))
        return true;
    const auto hn = leadingNumber (h), wn = leadingNumber (w);
    if (hn && wn)
        return std::abs (*hn - *wn) <= std::max (1.0e-3, 1.0e-3 * std::abs (*wn));
    return false;
}

/** Normalised value whose text is `want`; reports the closest text in `got`. */
std::optional<float> valueForText (juce::AudioProcessorParameter& p, const juce::String& want, juce::String& got)
{
    // 1. the plug-in's own conversion
    const float direct = p.getValueForText (want);
    if (std::isfinite (direct) && textMatches (p.getText (direct, 256), want))
    {
        got = p.getText (direct, 256);
        return direct;
    }
    // 2. choices / discrete steps: compare texts
    const int steps = p.getNumSteps();
    const auto wantNumber = leadingNumber (want);
    if (steps > 1 && steps <= 512)
    {
        std::optional<float> best;
        double bestErr = 1.0e300;
        for (int k = 0; k < steps; ++k)
        {
            const float v = (float) k / (float) (steps - 1);
            const auto t = p.getText (v, 256);
            if (t.trim().equalsIgnoreCase (want.trim()) || (! wantNumber && t.containsIgnoreCase (want)))
            {
                got = t;
                return v;
            }
            if (wantNumber)
                if (const auto n = leadingNumber (t))
                    if (std::abs (*n - *wantNumber) < bestErr)
                    {
                        bestErr = std::abs (*n - *wantNumber);
                        best = v;
                    }
        }
        if (best && bestErr <= std::max (1.0e-3, 1.0e-3 * std::abs (*wantNumber)))
        {
            got = p.getText (*best, 256);
            return best;
        }
        if (steps <= 64)
            return std::nullopt;
    }
    // 3. continuous: dense scan, then bisection on the bracketing interval
    if (! wantNumber)
        return std::nullopt;
    constexpr int kScan = 2000;
    std::vector<double> num (kScan + 1, std::nan (""));
    for (int i = 0; i <= kScan; ++i)
        if (const auto n = leadingNumber (p.getText ((float) i / kScan, 256)))
            num[(size_t) i] = *n;
    int bestI = -1;
    double bestErr = 1.0e300;
    for (int i = 0; i <= kScan; ++i)
        if (std::isfinite (num[(size_t) i]) && std::abs (num[(size_t) i] - *wantNumber) < bestErr)
        {
            bestErr = std::abs (num[(size_t) i] - *wantNumber);
            bestI = i;
        }
    if (bestI < 0)
        return std::nullopt;
    double lo = std::max (0, bestI - 1) / (double) kScan, hi = std::min (kScan, bestI + 1) / (double) kScan;
    double bestV = bestI / (double) kScan;
    for (int it = 0; it < 40; ++it)
    {
        const double a = lo + (hi - lo) / 3.0, b = hi - (hi - lo) / 3.0;
        const auto na = leadingNumber (p.getText ((float) a, 256)), nb = leadingNumber (p.getText ((float) b, 256));
        const double ea = na ? std::abs (*na - *wantNumber) : 1.0e300, eb = nb ? std::abs (*nb - *wantNumber) : 1.0e300;
        if (ea < bestErr) { bestErr = ea; bestV = a; }
        if (eb < bestErr) { bestErr = eb; bestV = b; }
        if (ea < eb) hi = b; else lo = a;
    }
    got = p.getText ((float) bestV, 256);
    return (float) bestV;
}

juce::OwnedArray<juce::PluginDescription> scan (juce::VST3PluginFormat& format, const juce::String& path)
{
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, path);
    if (types.isEmpty())
        fail ("no plug-in found in " + path);
    return types;
}

const juce::PluginDescription& pick (const juce::OwnedArray<juce::PluginDescription>& types, const juce::String& name)
{
    if (name.isEmpty())
        return *types[0];
    for (auto* t : types)
        if (t->name == name)
            return *t;
    for (auto* t : types)
        if (t->name.equalsIgnoreCase (name))
            return *t;
    for (auto* t : types)
        if (t->name.containsIgnoreCase (name))
            return *t;
    fail ("no plug-in named " + name);
}

std::unique_ptr<juce::AudioPluginInstance> load (juce::VST3PluginFormat& format, const juce::PluginDescription& d, double fs, int block)
{
    juce::String error;
    auto p = format.createInstanceFromDescription (d, fs, block, error);
    if (p == nullptr)
        fail ("cannot instantiate " + d.name + ": " + error);
    // some plug-ins finish their initialisation asynchronously on the message thread
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    p->disableNonMainBuses();
    auto layout = p->getBusesLayout();
    if (! layout.inputBuses.isEmpty())
        layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    if (! layout.outputBuses.isEmpty())
        layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    p->setBusesLayout (layout);
    return p;
}

void writeJson (const juce::String& path, const juce::var& v)
{
    const auto text = juce::JSON::toString (v, false);
    if (path.isEmpty())
        std::cout << text << std::endl;
    else if (! juce::File (path).replaceWithText (text))
        fail ("cannot write " + path);
}

int runScan (const Args& a)
{
    juce::VST3PluginFormat format;
    const auto types = scan (format, a.plugin);
    juce::Array<juce::var> list;
    for (auto* t : types)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", t->name);
        o->setProperty ("manufacturer", t->manufacturerName);
        o->setProperty ("version", t->version);
        o->setProperty ("category", t->category);
        o->setProperty ("inputs", t->numInputChannels);
        o->setProperty ("outputs", t->numOutputChannels);
        list.add (juce::var (o));
    }
    writeJson (a.json, list);
    return 0;
}

int runParams (const Args& a)
{
    juce::VST3PluginFormat format;
    const auto types = scan (format, a.plugin);
    const auto& d = pick (types, a.name);
    auto p = load (format, d, 48000.0, 512);
    juce::Array<juce::var> list;
    int index = 0;
    for (auto* q : p->getParameters())
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("index", index++);
        o->setProperty ("name", q->getName (256));
        o->setProperty ("label", q->getLabel());
        o->setProperty ("steps", q->getNumSteps());
        o->setProperty ("discrete", q->isDiscrete());
        o->setProperty ("value", q->getValue());
        o->setProperty ("text", q->getCurrentValueAsText());
        juce::Array<juce::var> samples;
        for (const float v : { 0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f })
            samples.add (q->getText (v, 256));
        o->setProperty ("samples", samples);
        list.add (juce::var (o));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty ("plugin", d.name);
    root->setProperty ("manufacturer", d.manufacturerName);
    root->setProperty ("version", d.version);
    root->setProperty ("latency", p->getLatencySamples());
    root->setProperty ("parameters", list);
    writeJson (a.json, juce::var (root));
    return 0;
}

int runRender (const Args& a)
{
    zygote::tools::AudioData input;
    std::string err;
    if (! zygote::tools::readWav (a.in.toStdString(), input, err))
        fail ("cannot read " + a.in + ": " + juce::String (err));
    const double fs = input.sampleRate;
    const int n = input.numSamples();

    juce::VST3PluginFormat format;
    const auto types = scan (format, a.plugin);
    const auto& d = pick (types, a.name);
    auto p = load (format, d, fs, a.block);
    p->setNonRealtime (a.offline);
    p->setRateAndBufferSizeDetails (fs, a.block);
    p->prepareToPlay (fs, a.block);

    // parameters
    auto* settings = new juce::DynamicObject();
    for (const auto& [name, text] : a.sets)
    {
        auto* q = findParameter (*p, name);
        if (q == nullptr)
            fail ("no parameter " + name + " in " + d.name);
        juce::String got;
        const auto v = valueForText (*q, text, got);
        if (! v)
            fail ("cannot set " + q->getName (256) + " to '" + text + "' in " + d.name);
        q->setValueNotifyingHost (*v);
        settings->setProperty (q->getName (256), got);
    }
    for (const auto& [name, value] : a.setsNormalised)
    {
        auto* q = findParameter (*p, name);
        if (q == nullptr)
            fail ("no parameter " + name + " in " + d.name);
        q->setValueNotifyingHost ((float) std::clamp (value, 0.0, 1.0));
        settings->setProperty (q->getName (256), q->getText ((float) std::clamp (value, 0.0, 1.0), 256));
    }

    const int busIn = std::max (1, p->getMainBusNumInputChannels());
    const int busOut = std::max (1, p->getMainBusNumOutputChannels());
    const int width = std::max (p->getTotalNumInputChannels(), p->getTotalNumOutputChannels());
    juce::AudioBuffer<float> buf (std::max (1, width), a.block);
    juce::MidiBuffer midi;

    auto processSilence = [&] (int samples)
    {
        for (int done = 0; done < samples; done += a.block)
        {
            buf.clear();
            p->processBlock (buf, midi);
            midi.clear();
        }
    };
    // Renders `count` samples of the input (zeros past its end) and, if `out` is not null, stores
    // the main-bus output. Returns the wall time spent inside processBlock.
    auto renderPass = [&] (int count, std::vector<std::vector<float>>* out)
    {
        double seconds = 0.0;
        for (int pos = 0; pos < count; pos += a.block)
        {
            const int len = std::min (a.block, count - pos);
            buf.clear();
            for (int c = 0; c < busIn; ++c)
            {
                const auto& src = input.channels[(size_t) std::min (c, input.numChannels() - 1)];
                for (int i = 0; i < len; ++i)
                    buf.setSample (c, i, pos + i < n ? src[(size_t) (pos + i)] : 0.0f);
            }
            const auto t0 = std::chrono::steady_clock::now();
            p->processBlock (buf, midi);
            seconds += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            midi.clear();
            if (out != nullptr)
                for (int c = 0; c < (int) out->size(); ++c)
                    for (int i = 0; i < len; ++i)
                        (*out)[(size_t) c].push_back (buf.getSample (std::min (c, busOut - 1), i));
        }
        return seconds;
    };

    processSilence ((int) std::lround (a.warmupS * fs)); // parameter ramps settle
    // Some plug-ins report a latency change from a message-thread timer (ZYGOTE GATE: 4 Hz): let
    // the message loop run before reading it.
    juce::MessageManager::getInstance()->runDispatchLoopUntil (700);
    processSilence ((int) std::lround (0.1 * fs));
    const int latency = std::max (0, p->getLatencySamples());
    const int tail = (int) std::lround (a.tailS * fs);
    std::vector<std::vector<float>> raw ((size_t) 2);
    std::vector<double> times;
    times.push_back (renderPass (n + latency + tail, &raw));
    for (int r = 1; r < a.repeats; ++r)
    {
        p->releaseResources();
        p->prepareToPlay (fs, a.block);
        processSilence ((int) std::lround (a.warmupS * fs));
        times.push_back (renderPass (n, nullptr));
    }
    p->releaseResources();

    zygote::tools::AudioData output;
    output.sampleRate = fs;
    output.channels.assign (2, std::vector<float> ((size_t) (n + tail), 0.0f));
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n + tail; ++i)
            output.channels[(size_t) c][(size_t) i] = raw[(size_t) c][(size_t) (i + latency)];
    if (! zygote::tools::writeWavFloat32 (a.out.toStdString(), output, err))
        fail ("cannot write " + a.out + ": " + juce::String (err));

    auto sorted = times;
    std::sort (sorted.begin(), sorted.end());
    auto* o = new juce::DynamicObject();
    o->setProperty ("plugin", d.name);
    o->setProperty ("manufacturer", d.manufacturerName);
    o->setProperty ("version", d.version);
    o->setProperty ("latency", latency);
    o->setProperty ("sample_rate", fs);
    o->setProperty ("block", a.block);
    o->setProperty ("offline", a.offline);
    o->setProperty ("seconds_audio", n / fs);
    o->setProperty ("first_pass_seconds", times[0] * n / (double) (n + latency + tail));
    o->setProperty ("best_seconds", sorted.front());
    o->setProperty ("median_seconds", sorted[sorted.size() / 2]);
    o->setProperty ("settings", juce::var (settings));
    writeJson (a.json, juce::var (o));
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto a = parse (argc, argv);
    if (a.mode == "scan")
        return runScan (a);
    if (a.mode == "params")
        return runParams (a);
    return runRender (a);
}

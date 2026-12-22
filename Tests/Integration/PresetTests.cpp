// Factory preset library and preset manager: every preset parses, is complete, stays inside the
// parameter ranges, loads, and renders a speech-like test signal with finite output, respected
// ceiling and preserved speech; user preset operations work and never touch factory presets.
#include "DSP/ZSCA/ZscaStrategy.h"
#include "PluginProcessor/PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>

#include <set>

using zygote::ZygoteGateProcessor;
using zygote::presets::PresetManager;
namespace id = zygote::params::id;

namespace
{
/** Vowel-like bursts (-18 dBFS peak) separated by -65 dBFS noise pauses, plus isolated 0 dBFS peaks. */
juce::AudioBuffer<float> testSignal (double fs, double seconds)
{
    const int n = (int) (fs * seconds);
    juce::AudioBuffer<float> b (2, n);
    juce::Random rng (5);
    double phase = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / fs;
        const bool speaking = std::fmod (t, 1.0) < 0.55;
        phase += 2.0 * juce::MathConstants<double>::pi * 150.0 / fs;
        double v = 0.0;
        if (speaking)
        {
            for (int k = 1; k < 16; ++k)
                v += std::sin (k * phase) / k;
            v *= 0.126 / 1.8; // about -18 dBFS peak
        }
        v += 0.00056 * (rng.nextFloat() * 2.0f - 1.0f) * 1.7; // about -65 dBFS RMS
        if (i % (int) (0.77 * fs) == 1000)
            v = 0.99; // isolated full-scale peak
        b.setSample (0, i, (float) v);
        b.setSample (1, i, (float) (0.9 * v));
    }
    return b;
}

float paramValue (ZygoteGateProcessor& p, const char* pid)
{
    auto* param = p.getValueTreeState().getParameter (pid);
    return param->convertFrom0to1 (param->getValue());
}

struct TempPresetFolder
{
    TempPresetFolder()
    {
        folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("zygate_preset_tests_" + juce::String (juce::Random::getSystemRandom().nextInt()));
        folder.createDirectory();
        PresetManager::setRootDirectoryOverride (folder);
    }
    ~TempPresetFolder()
    {
        PresetManager::setRootDirectoryOverride ({});
        folder.deleteRecursively();
    }
    juce::File folder;
};
} // namespace

TEST_CASE ("Factory preset library: complete, unique, in range", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempPresetFolder tmp;
    ZygoteGateProcessor p;
    auto& pm = p.getPresetManager();
    const auto& list = pm.getPresets();
    // specification: at least 100, about 120-150 as the initial target (v0.1 144, v0.2 150, v0.3 152)
    REQUIRE (list.size() >= 120);
    REQUIRE (list.size() <= 160);

    std::set<juce::String> names, categories;
    for (const auto& info : list)
    {
        INFO ("preset " << info.name);
        REQUIRE (info.factory);
        CHECK (names.insert (info.name).second);
        categories.insert (info.category);
        CHECK (info.description.length() > 20);
        CHECK (info.intendedSource.isNotEmpty());
        CHECK (info.expectedBehavior.isNotEmpty());
        CHECK (info.limitations.isNotEmpty());

        zygote::presets::PresetInfo parsed;
        juce::var params;
        REQUIRE (PresetManager::parse (info.json, parsed, params).wasOk());
        for (const auto& prop : params.getDynamicObject()->getProperties())
        {
            INFO ("parameter " << prop.name.toString());
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p.getValueTreeState().getParameter (prop.name.toString()));
            REQUIRE (ranged != nullptr);
            CHECK_FALSE (zygote::params::isExcludedFromPresets (prop.name.toString()));
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (ranged))
                CHECK (choice->choices.contains (prop.value.toString()));
            else if (! prop.value.isBool())
            {
                const auto range = ranged->getNormalisableRange();
                const double v = (double) prop.value;
                CHECK (v >= range.start - 1.0e-6);
                CHECK (v <= range.end + 1.0e-6);
            }
        }
    }
    for (const char* c : { "Vocal Cleanup", "Podcast", "Singing", "Gate", "Expansion", "Limiting", "Combined Processing" })
        CHECK (categories.count (c) == 1);
}

TEST_CASE ("Every factory preset loads and renders safely", "[presets][render]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempPresetFolder tmp;
    const double fs = 48000.0;
    const auto input = testSignal (fs, 3.0);
    ZygoteGateProcessor probe;
    const int count = (int) probe.getPresetManager().getPresets().size();
    for (int i = 0; i < count; ++i)
    {
        ZygoteGateProcessor p;
        auto& pm = p.getPresetManager();
        const auto name = pm.getPresets()[(size_t) i].name;
        INFO ("preset " << name);
        REQUIRE (pm.load (i));
        CHECK (pm.getCurrentName() == name);

        p.setPlayConfigDetails (2, 2, fs, 512);
        p.prepareToPlay (fs, 512);
        juce::AudioBuffer<float> out (input);
        juce::MidiBuffer midi;
        for (int off = 0; off < out.getNumSamples(); off += 512)
        {
            const int len = juce::jmin (512, out.getNumSamples() - off);
            juce::AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, off, len);
            p.processBlock (view, midi);
        }

        const int lat = p.getLatencySamples();
        float peak = 0.0f;
        bool finite = true;
        double speechIn = 0.0, speechOut = 0.0;
        for (int s = lat; s < out.getNumSamples(); ++s)
        {
            const float y = out.getSample (0, s);
            finite = finite && std::isfinite (y);
            peak = juce::jmax (peak, std::abs (y), std::abs (out.getSample (1, s)));
            const double t = (s - lat) / fs;
            if (t > 1.0 && std::fmod (t, 1.0) > 0.1 && std::fmod (t, 1.0) < 0.5)
            {
                speechIn += (double) input.getSample (0, s - lat) * input.getSample (0, s - lat);
                speechOut += (double) y * y;
            }
        }
        CHECK (finite);
        const bool limiterOn = paramValue (p, id::limOn) >= 0.5f;
        if (limiterOn && paramValue (p, id::outputGain) <= 0.0f)
            CHECK (20.0f * std::log10 (juce::jmax (peak, 1.0e-9f)) <= paramValue (p, id::limCeiling) + 0.01f);
        // Speech at -18 dBFS must survive every preset (no preset gates or crushes normal speech). A duck
        // preset is the exception by design: with the internal key (routing is not stored in presets)
        // the signal ducks itself by the range while it is loud.
        const double speechChange = 10.0 * std::log10 (std::max (speechOut, 1e-20) / std::max (speechIn, 1e-20));
        const bool duck = paramValue (p, id::gateOn) >= 0.5f && paramValue (p, id::gateFunction) >= 0.5f;
        if (duck)
            CHECK (speechChange > -(paramValue (p, id::gateRange) + 1.0));
        else
            CHECK (speechChange > -9.0);
    }
}

TEST_CASE ("User presets: save, rename, duplicate, delete; factory presets protected", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempPresetFolder tmp;
    ZygoteGateProcessor p;
    auto& pm = p.getPresetManager();
    const int factoryCount = (int) pm.getPresets().size();

    auto* thr = p.getValueTreeState().getParameter (id::gateThreshold);
    thr->setValueNotifyingHost (thr->convertTo0to1 (-41.0f));
    REQUIRE (pm.saveUser ("My Test Preset", "User", "test").wasOk());
    REQUIRE ((int) pm.getPresets().size() == factoryCount + 1);
    const int userIndex = pm.getCurrentIndex();
    REQUIRE (userIndex >= factoryCount);

    thr->setValueNotifyingHost (thr->convertTo0to1 (-70.0f));
    REQUIRE (pm.load (userIndex));
    CHECK (std::abs (paramValue (p, id::gateThreshold) + 41.0f) < 0.06f);

    REQUIRE (pm.renameUser (userIndex, "Renamed Preset").wasOk());
    CHECK (pm.getCurrentName() == "Renamed Preset");
    REQUIRE (pm.duplicate (pm.getCurrentIndex()).wasOk());
    CHECK ((int) pm.getPresets().size() == factoryCount + 2);

    pm.toggleFavourite (pm.getCurrentIndex());
    CHECK (pm.isFavourite (pm.getCurrentIndex()));

    CHECK (pm.deleteUser (0).failed());     // factory presets cannot be deleted
    CHECK (pm.renameUser (0, "x").failed()); // nor renamed
    REQUIRE (pm.deleteUser (pm.getCurrentIndex()).wasOk());
    CHECK ((int) pm.getPresets().size() == factoryCount + 1);
}

TEST_CASE ("Mode defaults written to the state match the DSP's suggested values", "[presets][modes]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteGateProcessor p;
    for (int m = 0; m < zygote::dsp::kNumModes; ++m)
    {
        const auto mode = (zygote::dsp::ZscaMode) m;
        zygote::params::applyModeDefaults (p.getValueTreeState(), mode);
        const auto d = zygote::dsp::modeDefaults (mode);
        INFO ("mode " << zygote::dsp::modeName (mode));
        CHECK (std::abs (paramValue (p, id::gateThreshold) - (float) d.gate.thresholdDb) < 0.06f);
        CHECK (std::abs (paramValue (p, id::gateRange) - (float) d.gate.rangeDb) < 0.06f);
        CHECK (std::abs (paramValue (p, id::limCeiling) - (float) d.limiter.ceilingDb) < 0.01f);
        CHECK ((paramValue (p, id::expOn) >= 0.5f) == d.expander.enabled);
    }
}

TEST_CASE ("Preset bundles: export user or all presets, import with renaming, invalid entries skipped", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    TempPresetFolder tmp;
    ZygoteGateProcessor p;
    auto& pm = p.getPresetManager();
    const int factoryCount = (int) pm.getPresets().size();
    const auto dir = zygote::presets::PresetManager::getRootDirectory();

    CHECK (pm.exportBundle (dir.getChildFile ("empty.zgbundle"), false).failed()); // no user presets yet
    auto* thr = p.getValueTreeState().getParameter (id::gateThreshold);
    thr->setValueNotifyingHost (thr->convertTo0to1 (-33.0f));
    REQUIRE (pm.saveUser ("Bundle One", "User", "first").wasOk());
    thr->setValueNotifyingHost (thr->convertTo0to1 (-44.0f));
    REQUIRE (pm.saveUser ("Bundle Two", "User", "second").wasOk());

    const auto userBundle = dir.getChildFile ("user.zgbundle");
    REQUIRE (pm.exportBundle (userBundle, false).wasOk());
    const auto allBundle = dir.getChildFile ("all.zgbundle");
    REQUIRE (pm.exportBundle (allBundle, true).wasOk());
    juce::var parsed;
    REQUIRE (juce::JSON::parse (allBundle.loadFileAsString(), parsed).wasOk());
    CHECK (parsed["presets"].getArray()->size() == factoryCount + 2);

    // Importing the user bundle again: both names exist, so both come in renamed.
    int imported = 0, skipped = 0;
    REQUIRE (pm.importBundle (userBundle, imported, skipped).wasOk());
    CHECK (imported == 2);
    CHECK (skipped == 0);
    bool found = false;
    for (int i = 0; i < (int) pm.getPresets().size(); ++i)
        if (pm.getPresets()[(size_t) i].name == "Bundle One (imported)")
        {
            found = true;
            REQUIRE (pm.load (i));
            CHECK (std::abs (paramValue (p, id::gateThreshold) + 33.0f) < 0.06f);
        }
    CHECK (found);

    // A bundle with one valid and one invalid entry.
    const auto mixed = dir.getChildFile ("mixed.zgbundle");
    mixed.replaceWithText (R"({"schema":"zygote-gate-bundle","schemaVersion":1,"presets":[)"
                           R"({"schema":"zygote-gate-preset","schemaVersion":1,"name":"Solo","parameters":{"gateThreshold":-20}},)"
                           R"({"schema":"something-else","name":"Bad"}]})");
    REQUIRE (pm.importBundle (mixed, imported, skipped).wasOk());
    CHECK (imported == 1);
    CHECK (skipped == 1);
    // A single preset file is accepted too; a non-preset file is refused.
    const auto single = dir.getChildFile ("single.json");
    single.replaceWithText (R"({"schema":"zygote-gate-preset","schemaVersion":1,"name":"Single","parameters":{}})");
    REQUIRE (pm.importBundle (single, imported, skipped).wasOk());
    CHECK (imported == 1);
    const auto junk = dir.getChildFile ("junk.json");
    junk.replaceWithText (R"({"hello":1})");
    CHECK (pm.importBundle (junk, imported, skipped).failed());
}

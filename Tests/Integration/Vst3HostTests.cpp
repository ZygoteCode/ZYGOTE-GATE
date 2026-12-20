// Loads the BUILT ZYGOTE GATE.vst3 through JUCE's VST3 hosting code (Steinberg interfaces), as a
// host would: identity, latency, parameters, bypass, processing at several rates, state.
#include <juce_audio_processors/juce_audio_processors.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#ifndef ZYGOTE_VST3_PATH
 #error "ZYGOTE_VST3_PATH must point to the built .vst3 bundle"
#endif

namespace
{
std::unique_ptr<juce::AudioPluginInstance> loadPlugin (double fs, int block)
{
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, ZYGOTE_VST3_PATH);
    REQUIRE (types.size() == 1);
    juce::String error;
    auto instance = format.createInstanceFromDescription (*types[0], fs, block, error);
    INFO ("error: " << error);
    REQUIRE (instance != nullptr);
    return instance;
}

juce::AudioProcessorParameter* findParameter (juce::AudioPluginInstance& p, const juce::String& name)
{
    for (auto* param : p.getParameters())
        if (param->getName (64) == name)
            return param;
    return nullptr;
}
} // namespace

TEST_CASE ("The built VST3 is discovered with the right identity", "[vst3]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, ZYGOTE_VST3_PATH);
    REQUIRE (types.size() == 1);
    CHECK (types[0]->name == "ZYGOTE GATE");
    CHECK (types[0]->manufacturerName == "ZygoteCode");
    CHECK (types[0]->category.containsIgnoreCase ("Dynamics"));
    CHECK_FALSE (types[0]->isInstrument);
}

TEST_CASE ("The built VST3 processes audio in a VST3 host", "[vst3]")
{
    const double fs = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    juce::ScopedJuceInitialiser_GUI juce;
    auto plugin = loadPlugin (fs, 512);
    plugin->enableAllBuses();
    plugin->setPlayConfigDetails (2, 2, fs, 512);
    plugin->prepareToPlay (fs, 512);

    CHECK (plugin->getLatencySamples() >= 0);
    CHECK (plugin->getParameters().size() >= 46);
    CHECK (plugin->getBypassParameter() != nullptr);

    juce::AudioBuffer<float> buffer (plugin->getTotalNumInputChannels(), 512);
    juce::MidiBuffer midi;
    juce::Random rng (3);
    for (int b = 0; b < (int) (fs / 512.0); ++b)
    {
        buffer.clear();
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                buffer.setSample (c, i, 0.5f * (rng.nextFloat() * 2.0f - 1.0f));
        plugin->processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                REQUIRE (std::isfinite (buffer.getSample (c, i)));
    }
    plugin->releaseResources();
}

TEST_CASE ("Plugin state survives a host save / load cycle", "[vst3]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    auto a = loadPlugin (48000.0, 256);
    auto b = loadPlugin (48000.0, 256);
    auto* threshold = findParameter (*a, "Gate Threshold");
    REQUIRE (threshold != nullptr);
    threshold->setValueNotifyingHost (0.25f);

    juce::MemoryBlock state;
    a->getStateInformation (state);
    b->setStateInformation (state.getData(), (int) state.getSize());
    auto* thresholdB = findParameter (*b, "Gate Threshold");
    REQUIRE (thresholdB != nullptr);
    CHECK (std::abs (thresholdB->getValue() - 0.25f) < 1.0e-3f);
}

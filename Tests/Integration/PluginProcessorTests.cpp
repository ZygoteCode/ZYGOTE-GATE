// JUCE-side integration tests: parameters, state, bus layouts, processing through the plugin class.
#include "DSP/ZSCA/ZscaStrategy.h"
#include "PluginEditor/PluginEditor.h"
#include "PluginProcessor/PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>

#include <set>

using zygote::ZygoteGateProcessor;
using zygote::ZygoteGateEditor;
namespace id = zygote::params::id;

TEST_CASE ("Plugin exposes every parameter with a unique stable ID", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteGateProcessor p;
    const auto& params = p.getParameters();
    REQUIRE (params.size() == zygote::params::kNumParameters);
    std::set<juce::String> ids;
    for (auto* param : params)
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param);
        REQUIRE (ranged != nullptr);
        ids.insert (ranged->getParameterID());
    }
    CHECK ((int) ids.size() == zygote::params::kNumParameters);
    for (const auto* pid : zygote::params::kAllIds)
        CHECK (ids.count (pid) == 1);
    CHECK (p.getBypassParameter() != nullptr);
}

TEST_CASE ("Plugin supports mono, stereo and surround up to 7.1, rejects mismatched layouts", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteGateProcessor p;
    juce::AudioProcessor::BusesLayout stereo, mono, mismatch;
    stereo.inputBuses.add (juce::AudioChannelSet::stereo());
    stereo.inputBuses.add (juce::AudioChannelSet::disabled());
    stereo.outputBuses.add (juce::AudioChannelSet::stereo());
    mono.inputBuses.add (juce::AudioChannelSet::mono());
    mono.inputBuses.add (juce::AudioChannelSet::mono());
    mono.outputBuses.add (juce::AudioChannelSet::mono());
    mismatch.inputBuses.add (juce::AudioChannelSet::mono());
    mismatch.outputBuses.add (juce::AudioChannelSet::stereo());
    CHECK (p.checkBusesLayoutSupported (stereo));
    CHECK (p.checkBusesLayoutSupported (mono));
    CHECK_FALSE (p.checkBusesLayoutSupported (mismatch));
    // surround up to 7.1 (same layout in and out), with a disabled, stereo or matching sidechain
    for (const auto& set : { juce::AudioChannelSet::createLCR(), juce::AudioChannelSet::quadraphonic(),
                             juce::AudioChannelSet::create5point1(), juce::AudioChannelSet::create7point1() })
    {
        juce::AudioProcessor::BusesLayout sur;
        sur.inputBuses.add (set);
        sur.inputBuses.add (juce::AudioChannelSet::stereo());
        sur.outputBuses.add (set);
        CHECK (p.checkBusesLayoutSupported (sur));
    }
    juce::AudioProcessor::BusesLayout odd;
    odd.inputBuses.add (juce::AudioChannelSet::create5point1());
    odd.outputBuses.add (juce::AudioChannelSet::create7point1());
    CHECK_FALSE (p.checkBusesLayoutSupported (odd));
}

TEST_CASE ("Plugin state round-trips through get/setStateInformation", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteGateProcessor a, b;
    auto* thr = a.getValueTreeState().getParameter (id::gateThreshold);
    auto* ceil = a.getValueTreeState().getParameter (id::limCeiling);
    thr->setValueNotifyingHost (thr->convertTo0to1 (-37.5f));
    ceil->setValueNotifyingHost (ceil->convertTo0to1 (-2.0f));
    juce::MemoryBlock block;
    a.getStateInformation (block);
    b.setStateInformation (block.getData(), (int) block.getSize());
    auto* thrB = b.getValueTreeState().getParameter (id::gateThreshold);
    auto* ceilB = b.getValueTreeState().getParameter (id::limCeiling);
    CHECK (std::abs (thrB->convertFrom0to1 (thrB->getValue()) + 37.5f) < 0.05f);
    CHECK (std::abs (ceilB->convertFrom0to1 (ceilB->getValue()) + 2.0f) < 0.01f);
}

TEST_CASE ("Plugin processes a stereo block with finite output", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteGateProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::Random rng (7);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
            buffer.setSample (c, i, 0.25f * (rng.nextFloat() * 2.0f - 1.0f));
    juce::MidiBuffer midi;
    p.processBlock (buffer, midi);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
            REQUIRE (std::isfinite (buffer.getSample (c, i)));
}

TEST_CASE ("Editor lays out and paints every view at the size limits and at 1x / 2x pixel density", "[plugin][ui]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteGateProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> base (p.createEditorAndMakeActive());
    auto* editor = dynamic_cast<ZygoteGateEditor*> (base.get());
    REQUIRE (editor != nullptr);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    for (int b = 0; b < 40; ++b)
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i)
                buffer.setSample (c, i, 0.3f * std::sin (0.05f * (float) (b * 512 + i)));
        p.processBlock (buffer, midi);
        editor->refreshFromProcessor();
    }
    for (const auto view : { ZygoteGateEditor::CentreView::History, ZygoteGateEditor::CentreView::Curves,
                             ZygoteGateEditor::CentreView::Engineering })
    {
        editor->setCentreView (view);
        for (const auto& size : { juce::Point<int> (1160, 780), juce::Point<int> (1280, 930), juce::Point<int> (2560, 1860) })
        {
            editor->setSize (size.x, size.y);
            editor->refreshFromProcessor();
            for (const float scale : { 1.0f, 2.0f })
            {
                const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, scale);
                CHECK (image.getWidth() == juce::roundToInt ((float) size.x * scale));
                CHECK (image.getHeight() == juce::roundToInt ((float) size.y * scale));
            }
        }
    }
    // Every visible control stays inside the window.
    editor->setSize (1160, 780);
    std::function<void (juce::Component&)> check = [&] (juce::Component& c) {
        for (auto* child : c.getChildren())
        {
            if (! child->isVisible())
                continue;
            const auto r = editor->getLocalArea (child, child->getLocalBounds());
            INFO ("component " << child->getTitle() << " " << child->getName());
            CHECK (editor->getLocalBounds().contains (r));
            check (*child);
        }
    };
    check (*editor);
}

TEST_CASE ("A/B morph interpolates between intact slots and lands exactly on A or B", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juce;
    ZygoteGateProcessor p;
    auto& st = p.getValueTreeState();
    auto set = [&] (const char* pid, float v) { auto* q = st.getParameter (pid); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
    auto get = [&] (const char* pid) { auto* q = st.getParameter (pid); return q->convertFrom0to1 (q->getValue()); };
    set (id::gateThreshold, -50.0f);
    set (id::gateDetector, 0.0f); // Peak
    p.toggleComparison();         // now editing B (a copy of A)
    set (id::gateThreshold, -30.0f);
    set (id::gateDetector, 1.0f); // RMS
    p.beginMorph();
    p.setMorph (0.5f);
    CHECK (std::abs (get (id::gateThreshold) + 40.0f) < 0.11f); // linear range: midpoint
    CHECK (juce::roundToInt (get (id::gateDetector)) == 1);    // discrete: nearer slot (B at 0.5)
    p.setMorph (0.25f);
    CHECK (std::abs (get (id::gateThreshold) + 45.0f) < 0.11f);
    CHECK (juce::roundToInt (get (id::gateDetector)) == 0);
    p.setMorph (0.0f);
    CHECK (get (id::gateThreshold) == -50.0f);
    p.setMorph (1.0f);
    CHECK (get (id::gateThreshold) == -30.0f);
    p.setMorph (0.3f);
    p.endMorph();
    p.toggleComparison(); // from the middle: jumps to the farther slot (B) with both slots intact
    CHECK (p.isComparingB());
    CHECK (get (id::gateThreshold) == -30.0f);
    p.toggleComparison();
    CHECK (! p.isComparingB());
    CHECK (get (id::gateThreshold) == -50.0f);
}

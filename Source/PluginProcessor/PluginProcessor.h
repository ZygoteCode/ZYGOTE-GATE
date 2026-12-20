#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/ZSCA/ZscaProcessor.h"
#include "Parameters/ParameterLayout.h"

namespace zygote
{
/** ZYGOTE GATE audio processor (JUCE side).

    All signal processing lives in the JUCE-independent zygote_gate_dsp library; this class only
    adapts host callbacks, buses (main + optional external sidechain), parameters and state. */
class ZygoteGateProcessor final : public juce::AudioProcessor
{
public:
    ZygoteGateProcessor();
    ~ZygoteGateProcessor() override = default;

    //==============================================================================
    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    //==============================================================================
    bool hasEditor() const override { return true; }
    const juce::String getName() const override;
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;
    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return state; }

protected:
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

private:
    juce::AudioProcessorEditor* createEditor() override;

    juce::AudioProcessorValueTreeState state;
    params::ParameterReader reader;
    dsp::ZscaProcessor zsca;
    juce::AudioParameterBool* bypassParameter = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteGateProcessor)
};

} // namespace zygote

#include "PluginProcessor/PluginProcessor.h"

namespace zygote
{
ZygoteGateProcessor::ZygoteGateProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state (*this, nullptr, "ZYGOTE_GATE_STATE", params::createParameterLayout()),
      reader (state)
{
    bypassParameter = dynamic_cast<juce::AudioParameterBool*> (state.getParameter (params::id::bypass));
    jassert (bypassParameter != nullptr);
    zsca.setParameters (reader.read());
}

const juce::String ZygoteGateProcessor::getName() const
{
    return "ZYGOTE GATE";
}

bool ZygoteGateProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    if (in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo())
        return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void ZygoteGateProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    zsca.setParameters (reader.read());
    zsca.prepare (sampleRate, maximumExpectedSamplesPerBlock, juce::jmax (1, getMainBusNumInputChannels()));
    setLatencySamples (zsca.getLatencySamples());
}

void ZygoteGateProcessor::releaseResources() {}

void ZygoteGateProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    auto main = getBusBuffer (buffer, true, 0);
    const int numMain = juce::jmin (main.getNumChannels(), dsp::ZscaProcessor::kMaxChannels);
    for (int c = getMainBusNumInputChannels(); c < getMainBusNumOutputChannels(); ++c)
        buffer.clear (c, 0, numSamples);

    const float* const* sc = nullptr;
    int numSc = 0;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled())
    {
        auto side = getBusBuffer (buffer, true, 1);
        numSc = side.getNumChannels();
        sc = numSc > 0 ? side.getArrayOfReadPointers() : nullptr;
    }

    zsca.setParameters (reader.read());
    zsca.process (main.getArrayOfWritePointers(), numMain, sc, numSc, numSamples);
}

juce::AudioProcessorParameter* ZygoteGateProcessor::getBypassParameter() const
{
    return bypassParameter;
}

void ZygoteGateProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto tree = state.copyState();
    tree.setProperty ("stateVersion", params::kStateVersion, nullptr);
    if (auto xml = tree.createXml())
        copyXmlToBinary (*xml, destData);
}

void ZygoteGateProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
            state.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* ZygoteGateProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor (*this);
}

} // namespace zygote

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new zygote::ZygoteGateProcessor();
}

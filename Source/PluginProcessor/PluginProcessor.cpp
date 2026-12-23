#include "PluginProcessor/PluginProcessor.h"

#include "PluginEditor/PluginEditor.h"

#if ZYGOTE_HAS_NEURAL_MODEL
 #include "ZygoteGateNeuralModel.h"
#endif

namespace zygote
{
namespace
{
    /** The network of the neural gate, read once per process and shared by all instances. Null in a build without one. */
    std::shared_ptr<const dsp::NeuralModel> neuralModel()
    {
#if ZYGOTE_HAS_NEURAL_MODEL
        static const auto model = []
        {
            std::string error;
            auto m = dsp::NeuralModel::read (ZygoteGateNeuralModel::gate_zgn, (std::size_t) ZygoteGateNeuralModel::gate_zgnSize, error);
            jassert (m != nullptr);
            return m;
        }();
        return model;
#else
        return nullptr;
#endif
    }
} // namespace

ZygoteGateProcessor::ZygoteGateProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state (*this, &undoManager, "ZYGOTE_GATE_STATE", params::createParameterLayout()),
      reader (state)
{
    bypassParameter = dynamic_cast<juce::AudioParameterBool*> (state.getParameter (params::id::bypass));
    jassert (bypassParameter != nullptr);
    zsca.setNeuralModel (neuralModel());
    zsca.setParameters (reader.read());
    zsca.setMeteringActive (false); // until an editor opens
    startTimerHz (4);
}

ZygoteGateProcessor::~ZygoteGateProcessor()
{
    stopTimer();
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
    // mono, stereo and the common surround layouts up to 7.1 (all channels linked by Stereo Link)
    static const juce::AudioChannelSet supported[] = {
        juce::AudioChannelSet::mono(),          juce::AudioChannelSet::stereo(),         juce::AudioChannelSet::createLCR(),
        juce::AudioChannelSet::quadraphonic(),  juce::AudioChannelSet::create5point0(),  juce::AudioChannelSet::create5point1(),
        juce::AudioChannelSet::create7point0(), juce::AudioChannelSet::create7point1()
    };
    if (std::find (std::begin (supported), std::end (supported), in) == std::end (supported))
        return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo() && sc != in)
            return false;
    }
    return true;
}

void ZygoteGateProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    zsca.setParameters (reader.read());
    zsca.prepare (sampleRate, maximumExpectedSamplesPerBlock, juce::jmax (1, getMainBusNumInputChannels()));
    latencyFromDsp.store (zsca.getLatencySamples());
    setLatencySamples (zsca.getLatencySamples());
}

void ZygoteGateProcessor::releaseResources() {}

void ZygoteGateProcessor::reset()
{
    zsca.flush(); // the host stops: what is still in the delay lines belongs to the old position
}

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
    latencyFromDsp.store (zsca.getLatencySamples(), std::memory_order_relaxed);
    publishMeters();
}

void ZygoteGateProcessor::publishMeters() noexcept
{
    const auto& t = zsca.getBlockTelemetry();
    constexpr auto relaxed = std::memory_order_relaxed;
    for (int c = 0; c < 2; ++c)
    {
        MeterState::raise (meters.inputPeak[c], t.inputPeak[c]);
        MeterState::raise (meters.outputPeak[c], t.outputPeak[c]);
    }
    MeterState::raise (meters.outputTruePeak, t.outputTruePeak);
    MeterState::raise (meters.gateGr, t.gateGrMax);
    MeterState::raise (meters.expanderGr, t.expanderGrMax);
    MeterState::raise (meters.downwardGr, t.downwardGrMax);
    MeterState::raise (meters.limiterGr, t.limiterGrMax);
    MeterState::raise (meters.transientness, t.transientness);
    if (t.active)
    {
        meters.activeSeen.store (true, relaxed);
        meters.autoActiveSeen.store (true, relaxed);
        MeterState::raise (meters.autoInputPeak, juce::jmax (t.inputPeak[0], t.inputPeak[1]));
    }
    meters.onsetRate.store ((float) zsca.getSignalMemory().onsetRate(), relaxed);
    meters.inputRmsDb.store (t.inputRmsDb, relaxed);
    meters.outputRmsDb.store (t.outputRmsDb, relaxed);
    meters.floorDb.store (t.floorDb, relaxed);
    meters.floorConfidence.store (t.floorConfidence, relaxed);
    meters.tail.store (t.tail, relaxed);
    meters.holdProgress.store (t.holdProgress, relaxed);
    meters.gateOpenDb.store (t.gateOpenDb, relaxed);
    meters.expanderLevelDb.store (t.expanderLevelDb, relaxed);
    meters.programLevelDb.store ((float) zsca.getSignalMemory().activeLevel(), relaxed);
    meters.gateState.store (t.gateState, relaxed);
    meters.safetyClamps.store (t.safetyClamps, relaxed);
    meters.ceilingOvers.fetch_add (t.ceilingOvers, relaxed);
    meters.numChannels.store (juce::jmin (2, getMainBusNumInputChannels()), relaxed);
    const auto loud = zsca.getLoudness();
    meters.lufsMomentary.store ((float) loud.momentary, relaxed);
    meters.lufsShortTerm.store ((float) loud.shortTerm, relaxed);
    meters.lufsIntegrated.store ((float) loud.integrated, relaxed);
    meters.matchGainDb.store ((float) loud.matchGainDb, relaxed);
    MeterState::raise (meters.chatter, t.chatter);
    MeterState::raise (meters.expanderBoost, t.expanderBoostMax);
    meters.gateThresholdDb.store (t.gateThresholdDb, relaxed);
    meters.floorLearning.store (t.floorLearning, relaxed);
    meters.neuralActive.store (t.neuralActive, relaxed);
    if (t.neuralActive)
    {
        meters.neuralVoice.store (t.neuralVoice, relaxed);
        meters.neuralBreath.store (t.neuralBreath, relaxed);
        for (std::size_t b = 0; b < t.neuralGainDb.size(); ++b)
            meters.neuralGainDb[b].store (t.neuralGainDb[b], relaxed);
    }
}

void ZygoteGateProcessor::timerCallback()
{
    // Latency follows the parameters; reported from the message thread. It comes from the parameters themselves and not from the last block, so
    // that a mode chosen while the host stands still is known before the next start.
    const int latency = latencyFromDsp.load (std::memory_order_relaxed) >= 0 ? zsca.latencyFor (reader.read()) : -1;
    if (latency >= 0 && latency != getLatencySamples())
        setLatencySamples (latency);
    if (++timerTicks % 2 == 0)
        autoController.update();
}

juce::AudioProcessorParameter* ZygoteGateProcessor::getBypassParameter() const
{
    return bypassParameter;
}

presets::PresetManager& ZygoteGateProcessor::getPresetManager()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (presetManager == nullptr)
        presetManager = std::make_unique<presets::PresetManager> (state);
    return *presetManager;
}

void ZygoteGateProcessor::applySlot (const juce::ValueTree& slot)
{
    for (auto* p : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() != params::id::bypass)
        {
            const auto child = slot.getChildWithProperty ("id", ranged->getParameterID());
            if (child.isValid())
            {
                ranged->beginChangeGesture();
                ranged->setValueNotifyingHost (ranged->convertTo0to1 ((float) (double) child.getProperty ("value")));
                ranged->endChangeGesture();
            }
        }
}

void ZygoteGateProcessor::toggleComparison()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (morphActive)
    {
        const bool toB = morphPos < 0.5f;
        applySlot (toB ? morphB : morphA);
        otherSlot = (toB ? morphA : morphB).createCopy();
        comparingB = toB;
        morphPos = toB ? 1.0f : 0.0f;
        morphActive = false;
        return;
    }
    auto current = state.copyState();
    if (! otherSlot.isValid())
        otherSlot = current.createCopy();
    const auto incoming = otherSlot;
    otherSlot = current;
    applySlot (incoming);
    comparingB = ! comparingB;
    morphPos = comparingB ? 1.0f : 0.0f;
}

void ZygoteGateProcessor::beginMorph()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (! morphActive)
    {
        auto current = state.copyState();
        if (! otherSlot.isValid())
            otherSlot = current.createCopy();
        morphA = comparingB ? otherSlot.createCopy() : current;
        morphB = comparingB ? current : otherSlot.createCopy();
        morphActive = true;
    }
    if (! morphGesture)
    {
        for (auto* p : getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
                ranged != nullptr && ranged->getParameterID() != params::id::bypass && ! params::isExcludedFromPresets (ranged->getParameterID()))
                ranged->beginChangeGesture();
        morphGesture = true;
    }
}

void ZygoteGateProcessor::setMorph (float t)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (! morphActive)
        beginMorph();
    morphPos = juce::jlimit (0.0f, 1.0f, t);
    for (auto* p : getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        if (ranged == nullptr || ranged->getParameterID() == params::id::bypass || params::isExcludedFromPresets (ranged->getParameterID()))
            continue;
        const auto a = morphA.getChildWithProperty ("id", ranged->getParameterID());
        const auto b = morphB.getChildWithProperty ("id", ranged->getParameterID());
        if (! a.isValid() || ! b.isValid())
            continue;
        const float va = ranged->convertTo0to1 ((float) (double) a.getProperty ("value"));
        const float vb = ranged->convertTo0to1 ((float) (double) b.getProperty ("value"));
        const bool discrete = dynamic_cast<juce::AudioParameterChoice*> (ranged) != nullptr
                              || dynamic_cast<juce::AudioParameterBool*> (ranged) != nullptr;
        const float v = morphPos <= 0.0f ? va : (morphPos >= 1.0f ? vb : (discrete ? (morphPos < 0.5f ? va : vb) : va + morphPos * (vb - va)));
        if (std::abs (v - ranged->getValue()) > 1.0e-7f)
            ranged->setValueNotifyingHost (v);
    }
}

void ZygoteGateProcessor::endMorph()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (morphGesture)
    {
        for (auto* p : getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
                ranged != nullptr && ranged->getParameterID() != params::id::bypass && ! params::isExcludedFromPresets (ranged->getParameterID()))
                ranged->endChangeGesture();
        morphGesture = false;
    }
    if (morphActive && (morphPos <= 0.0f || morphPos >= 1.0f))
    {
        comparingB = morphPos >= 1.0f;
        otherSlot = (comparingB ? morphA : morphB).createCopy();
        morphActive = false;
    }
}

void ZygoteGateProcessor::resetToDefaults()
{
    JUCE_ASSERT_MESSAGE_THREAD
    for (auto* p : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() != params::id::bypass)
        {
            ranged->beginChangeGesture();
            ranged->setValueNotifyingHost (ranged->getDefaultValue());
            ranged->endChangeGesture();
        }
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
        {
            state.replaceState (juce::ValueTree::fromXml (*xml)); // v1: no migration needed yet
            undoManager.clearUndoHistory();
        }
}

juce::AudioProcessorEditor* ZygoteGateProcessor::createEditor()
{
    return new ZygoteGateEditor (*this);
}

} // namespace zygote

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new zygote::ZygoteGateProcessor();
}

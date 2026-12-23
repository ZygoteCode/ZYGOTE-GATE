#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DSP/ZSCA/ZscaProcessor.h"
#include "Parameters/ParameterLayout.h"
#include "Presets/PresetManager.h"
#include "Utilities/AutoController.h"

namespace zygote
{
/** Lock-free meter values published by the audio thread once per block and read by the GUI.
    "Accumulated" fields hold the maximum since the GUI last read them (raise with a
    compare-exchange loop, read-and-clear with exchange), so no short event is lost whatever the
    host block size. The other fields hold the latest value. */
struct MeterState
{
    // accumulated maxima
    std::atomic<float> inputPeak[2] {}, outputPeak[2] {}, outputTruePeak {};
    std::atomic<float> gateGr {}, expanderGr {}, downwardGr {}, limiterGr {};
    std::atomic<float> transientness {};
    std::atomic<bool> activeSeen { false };
    // AUTO analysis (read only by the AutoController, so the GUI cannot steal its values)
    std::atomic<float> autoInputPeak {};
    std::atomic<bool> autoActiveSeen { false };
    std::atomic<float> onsetRate {};
    // latest values
    std::atomic<float> inputRmsDb { -120.0f }, outputRmsDb { -120.0f };
    std::atomic<float> floorDb { -120.0f }, floorConfidence {}, tail {}, holdProgress {};
    std::atomic<float> gateOpenDb { -120.0f }, expanderLevelDb { -120.0f }, programLevelDb { -120.0f };
    std::atomic<int> gateState { 0 }, numChannels { 2 };
    std::atomic<float> lufsMomentary { -200.0f }, lufsShortTerm { -200.0f }, lufsIntegrated { -200.0f }, matchGainDb {};
    std::atomic<float> chatter {}, gateThresholdDb { -50.0f }, expanderBoost {};
    std::atomic<bool> floorLearning { true };
    std::atomic<long> safetyClamps { 0 }, ceilingOvers { 0 };
    std::atomic<bool> neuralActive { false };
    std::atomic<float> neuralVoice {}, neuralBreath {};
    std::array<std::atomic<float>, 32> neuralGainDb {};

    static void raise (std::atomic<float>& a, float v) noexcept
    {
        float current = a.load (std::memory_order_relaxed);
        while (v > current && ! a.compare_exchange_weak (current, v, std::memory_order_relaxed)) {}
    }
    static float take (std::atomic<float>& a) noexcept { return a.exchange (0.0f, std::memory_order_relaxed); }
};

/** ZYGOTE GATE audio processor (JUCE side).

    All signal processing lives in the JUCE-independent zygote_gate_dsp library; this class only
    adapts host callbacks, buses (main + optional external sidechain), parameters, state, latency
    reporting, presets, undo/redo, A/B comparison and meters to it. */
class ZygoteGateProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    ZygoteGateProcessor();
    ~ZygoteGateProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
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
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    const MeterState& getMeters() const noexcept { return meters; }

    /** Created on first use, on the message thread (it reads preset files). */
    presets::PresetManager& getPresetManager();
    AutoController& getAutoController() noexcept { return autoController; }

    /** A/B comparison (message thread): swaps the current settings with the other slot. While a
        morph is in progress it jumps to the slot the morph is farther from. */
    void toggleComparison();
    [[nodiscard]] bool isComparingB() const noexcept { return comparingB; }

    /** A/B morphing (message thread): t = 0 is slot A, 1 is slot B, exactly; between them the
        continuous parameters are interpolated in their normalised (perceptual) range and choices /
        switches take the nearer slot. Both slots stay intact while morphing (a morph that ends at
        0 or 1 leaves that slot active). Session and monitoring parameters are not morphed. */
    void beginMorph();
    void setMorph (float t);
    void endMorph();
    [[nodiscard]] float getMorph() const noexcept { return morphPos; }

    /** Writes every parameter's default value (message thread). */
    void resetToDefaults();

    /** True if this build carries a network for the neural gate. */
    [[nodiscard]] bool hasNeuralModel() const noexcept { return zsca.hasNeuralModel(); }

    /** Restarts the integrated loudness measurement (any thread). */
    void resetLoudness() noexcept { zsca.requestLoudnessReset(); }
    /** The editor turns the display-only metering on while it is open (CPU saved otherwise). */
    void setMeteringActive (bool on) noexcept { zsca.setMeteringActive (on); }
    /** Loudness target shown by the meter (LUFS; stored with the session, not a parameter). */
    [[nodiscard]] float getLoudnessTarget() const { return (float) (double) state.state.getProperty ("lufsTarget", -16.0); }
    void setLoudnessTarget (float lufs) { state.state.setProperty ("lufsTarget", lufs, nullptr); }

protected:
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

private:
    juce::AudioProcessorEditor* createEditor() override;
    void publishMeters() noexcept;
    void timerCallback() override;

    juce::UndoManager undoManager { 30000, 30 };
    juce::AudioProcessorValueTreeState state;
    params::ParameterReader reader;
    dsp::ZscaProcessor zsca;
    MeterState meters;
    juce::AudioParameterBool* bypassParameter = nullptr;
    std::unique_ptr<presets::PresetManager> presetManager;
    juce::ValueTree morphA, morphB;
    float morphPos = 0.0f;
    bool morphActive = false, morphGesture = false;
    void applySlot (const juce::ValueTree& slot);
    AutoController autoController { *this };
    std::atomic<int> latencyFromDsp { -1 }; // -1: not prepared yet
    juce::ValueTree otherSlot;
    bool comparingB = false;
    int timerTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteGateProcessor)
};

} // namespace zygote

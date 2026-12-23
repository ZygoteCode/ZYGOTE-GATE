#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "UI/Controls.h"
#include "UI/Meters.h"
#include "UI/NeuralStrip.h"
#include "UI/PresetBar.h"
#include "UI/Views.h"
#include "UI/ZygoteLookAndFeel.h"

namespace zygote
{
class ZygoteGateProcessor;

/** ZYGOTE GATE editor (visual language of ZYGOTE COMP): header with preset browser, undo/redo,
    A/B comparison and bypass; mode row with AUTO, loudness-matched bypass and delta listen;
    input / gain-reduction / output / loudness meters; a centre view with three tabs (history with
    draggable thresholds, zoom and freeze; transfer curves; engineering measurements); the strip of the
    neural gate; three module panels (GATE, EXPANDER, LIMITER) with their enable switches; a collapsible two-row advanced
    strip. Reads meters lock-free at 50 Hz, scales with the window, supports keyboard navigation
    (Tab, arrows on controls, Ctrl+Z / Ctrl+Y) and a colour-blind-safe palette. */
class ZygoteGateEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    enum class CentreView
    {
        History,
        Curves,
        Engineering
    };

    explicit ZygoteGateEditor (ZygoteGateProcessor&);
    ~ZygoteGateEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Pulls the latest meter values from the processor (called by the 50 Hz timer; public so
        that the offline UI snapshot tool can drive it deterministically). */
    void refreshFromProcessor();
    void setCentreView (CentreView v);
    void setEngineeringView (bool on) { setCentreView (on ? CentreView::Engineering : CentreView::History); }
    /** Switches the palette; persist = store it as the shared user preference. */
    void setColourBlindPalette (bool on, bool persist = true);

private:
    void timerCallback() override { refreshFromProcessor(); }
    void setAdvancedVisible (bool visible);
    float param (const char* id) const;
    void setParam (const char* id, float value, int phase);
    void refreshAccents (juce::Component& root);
    void layoutAdvancedRow (juce::Rectangle<int> row, std::initializer_list<juce::Component*> cells);

    ZygoteGateProcessor& processor;
    ui::ZygoteLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips { this, 600 };

    ui::ModeSelector modeSelector;
    ui::PresetBar presetBar;
    ui::LevelMeter inputMeter { "IN", ui::LevelMeter::Kind::Level };
    ui::LevelMeter outputMeter { "OUT", ui::LevelMeter::Kind::Level };
    ui::LevelMeter grMeter { "GR", ui::LevelMeter::Kind::GainReduction };
    ui::LoudnessView loudnessView;
    ui::DynamicsView dynamicsView;
    ui::TransferCurves transferCurves;
    ui::MeasurementPanel measurementPanel;
    ui::EngineStatus engineStatus;

    ui::NeuralStrip neuralStrip;
    ui::ModulePanel gatePanel, expanderPanel, limiterPanel;
    ui::Knob gateThreshold, gateRange, gateAttack, gateHold, gateRelease, gateHysteresis, gatePreserve, gateBreath, gateOffset, gateVoice;
    ui::ChoiceBox gateFunction, gateThreshMode;
    ui::StackCell gateModes { gateFunction, gateThreshMode };
    ui::Knob expThreshold, expRatio, expKnee, expRange, expAttack, expRelease, expFloorOffset;
    ui::ChoiceBox expCharacter, expMode;
    ui::StackCell expModes { expCharacter, expMode };
    ui::Knob limCeiling, limInput, limLookahead, limRelease, limLink, limThreshold, limSoftClip, limTransient;
    ui::Toggle limTruePeak, limTpGuard;
    ui::StackCell limTp { limTruePeak, limTpGuard };
    ui::ChoiceBox limOversampling, limReleaseStyle;
    ui::StackCell limOsStyle { limOversampling, limReleaseStyle };

    ui::Knob inputGain, outputGain;
    ui::Knob stereoLink, scHpf, scLpf, scBellFreq, scBellGain, scBellQ, lookahead, floorValue, gateFloor, expAdaptiveRelease;
    ui::ChoiceBox scSource, stereoMode, coordination, floorMode, gateDetector, expDetector, latencyMode;
    ui::StackCell scSourceStereo { scSource, stereoMode }, detectors { gateDetector, expDetector },
        floorCoord { floorMode, coordination };
    ui::Toggle scListen, bypass, fixedLatency, outputSafe, loudnessMatch;
    ui::StackCell latencyStack { latencyMode, fixedLatency, 0.62f };
    juce::ComboBox deltaBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> deltaAttachment;
    juce::Slider autoAmountSlider, morphSlider;
    juce::Label autoAmountLabel;

    juce::TextButton undoButton { "UNDO" }, redoButton { "REDO" }, compareButton { "A / B" };
    juce::TextButton autoButton { "AUTO" }, recommendButton { "APPLY RECOMMENDED" };
    juce::TextButton advancedButton { "ADVANCED" }, paletteButton { "COLOUR-BLIND" };
    juce::TextButton historyTab { "HISTORY" }, curvesTab { "CURVES" }, engineeringTab { "ENGINEERING" };
    juce::ComboBox zoomBox, lufsTargetBox;
    juce::TextButton freezeButton { "FREEZE" }, lufsResetButton { "RESET" };

    bool advancedVisible = true;
    CentreView centreView = CentreView::History;
    int refreshCounter = 0;
    float truePeakHoldDb = -120.0f;
    int truePeakHoldTicks = 0;

    juce::Rectangle<int> headerArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteGateEditor)
};

} // namespace zygote

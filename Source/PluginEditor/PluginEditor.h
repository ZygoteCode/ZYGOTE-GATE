#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "UI/Controls.h"
#include "UI/Meters.h"
#include "UI/PresetBar.h"
#include "UI/ZygoteLookAndFeel.h"

namespace zygote
{
class ZygoteGateProcessor;

/** ZYGOTE GATE editor (visual language of ZYGOTE COMP): header with preset browser, undo/redo,
    A/B comparison and bypass; mode row with AUTO; input/output/GR meters; dynamics view with the
    individual contribution of each module (or the engineering view); three module panels (GATE,
    EXPANDER, LIMITER) with their enable switches; a collapsible advanced strip. Reads meters
    lock-free at 50 Hz and scales with the window. */
class ZygoteGateEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ZygoteGateEditor (ZygoteGateProcessor&);
    ~ZygoteGateEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Pulls the latest meter values from the processor (called by the 50 Hz timer; public so
        that the offline UI snapshot tool can drive it deterministically). */
    void refreshFromProcessor();
    void setEngineeringView (bool on);

private:
    void timerCallback() override { refreshFromProcessor(); }
    void setAdvancedVisible (bool visible);
    float param (const char* id) const;

    ZygoteGateProcessor& processor;
    ui::ZygoteLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips { this, 600 };

    ui::ModeSelector modeSelector;
    ui::PresetBar presetBar;
    ui::LevelMeter inputMeter { "IN", ui::LevelMeter::Kind::Level };
    ui::LevelMeter outputMeter { "OUT", ui::LevelMeter::Kind::Level };
    ui::LevelMeter grMeter { "GR", ui::LevelMeter::Kind::GainReduction };
    ui::DynamicsView dynamicsView;
    ui::MeasurementPanel measurementPanel;
    ui::EngineStatus engineStatus;

    ui::ModulePanel gatePanel, expanderPanel, limiterPanel;
    ui::Knob gateThreshold, gateRange, gateAttack, gateHold, gateRelease, gateHysteresis, gatePreserve, gateBreath;
    ui::Knob expThreshold, expRatio, expKnee, expRange, expAttack, expRelease, expFloorOffset;
    ui::ChoiceBox expCharacter;
    ui::Knob limCeiling, limInput, limLookahead, limRelease, limLink, limThreshold, limSoftClip, limTransient;
    ui::Toggle limTruePeak;
    ui::ChoiceBox limOversampling;

    ui::Knob inputGain, outputGain;
    ui::Knob stereoLink, scHpf, scLpf, lookahead, floorValue, gateFloor, expAdaptiveRelease;
    ui::ChoiceBox scSource, coordination, floorMode, gateDetector, expDetector;
    ui::Toggle scListen, bypass;
    juce::Slider autoAmountSlider;
    juce::Label autoAmountLabel;

    juce::TextButton undoButton { "UNDO" }, redoButton { "REDO" }, compareButton { "A / B" };
    juce::TextButton autoButton { "AUTO" }, recommendButton { "APPLY RECOMMENDED" };
    juce::TextButton advancedButton { "ADVANCED" }, engineeringButton { "ENGINEERING VIEW" };
    bool advancedVisible = true, engineering = false;
    int refreshCounter = 0;
    float truePeakHoldDb = -120.0f;
    int truePeakHoldTicks = 0;

    juce::Rectangle<int> headerArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteGateEditor)
};

} // namespace zygote

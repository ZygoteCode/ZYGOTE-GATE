# ------------------------------------------------------------------------------
#  Shared plugin code
#  An INTERFACE library holding the processor, editor, parameter and preset sources, so that the
#  plugin target and the integration tests compile exactly the same code.
# ------------------------------------------------------------------------------
add_library(zygate_plugin_shared INTERFACE)

# Factory presets are embedded in the binary so the plugin never depends on installed files.
file(GLOB_RECURSE ZYGOTE_FACTORY_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/Presets/Factory/*.json")
if (ZYGOTE_FACTORY_PRESET_FILES)
    juce_add_binary_data(zygate_factory_presets
        HEADER_NAME ZygoteGateFactoryPresets.h
        NAMESPACE ZygoteGateFactoryPresets
        SOURCES ${ZYGOTE_FACTORY_PRESET_FILES})
    set_target_properties(zygate_factory_presets PROPERTIES FOLDER "ZYGOTE")
    target_link_libraries(zygate_plugin_shared INTERFACE zygate_factory_presets)
endif()

# The trained network of the neural gate (docs/NEURAL_DESIGN.md), embedded like the presets. A build without it
# is complete: the neural gate then says that no model is installed.
set(ZYGOTE_NEURAL_MODEL "${PROJECT_SOURCE_DIR}/Models/gate.zgn")
if (EXISTS "${ZYGOTE_NEURAL_MODEL}")
    juce_add_binary_data(zygate_neural_model
        HEADER_NAME ZygoteGateNeuralModel.h
        NAMESPACE ZygoteGateNeuralModel
        SOURCES "${ZYGOTE_NEURAL_MODEL}")
    set_target_properties(zygate_neural_model PROPERTIES FOLDER "ZYGOTE")
    target_link_libraries(zygate_plugin_shared INTERFACE zygate_neural_model)
    target_compile_definitions(zygate_plugin_shared INTERFACE ZYGOTE_HAS_NEURAL_MODEL=1)
else()
    target_compile_definitions(zygate_plugin_shared INTERFACE ZYGOTE_HAS_NEURAL_MODEL=0)
endif()

target_sources(zygate_plugin_shared INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/PluginProcessor/PluginProcessor.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/PluginEditor/PluginEditor.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Parameters/ParameterLayout.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Presets/PresetManager.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Utilities/AutoController.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/PresetBar.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/ZygoteLookAndFeel.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/Meters.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/NeuralStrip.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/Controls.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/UI/Views.cpp"
)

target_include_directories(zygate_plugin_shared INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")

target_compile_definitions(zygate_plugin_shared INTERFACE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    ZYGOTE_VERSION_STRING="${PROJECT_VERSION}"
)

target_link_libraries(zygate_plugin_shared INTERFACE
    zygote_gate_dsp
    juce::juce_audio_utils
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

# ------------------------------------------------------------------------------
#  Plugin target
# ------------------------------------------------------------------------------
juce_add_plugin(ZygoteGate
    COMPANY_NAME                "ZygoteCode"
    COMPANY_WEBSITE             "https://github.com/ZygoteCode/ZYGOTE-GATE"
    BUNDLE_ID                   "com.zygotecode.zygotegate"
    PLUGIN_MANUFACTURER_CODE    Zygt
    PLUGIN_CODE                 ZgGt
    PRODUCT_NAME                "ZYGOTE GATE"
    PLUGIN_NAME                 "ZYGOTE GATE"
    DESCRIPTION                 "Adaptive gate, expander and limiter"
    VERSION                     "${PROJECT_VERSION}"
    FORMATS                     VST3 Standalone
    VST3_CATEGORIES             Fx Dynamics
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     ${ZYGOTE_COPY_PLUGIN}
    VST3_AUTO_MANIFEST          TRUE
)

target_link_libraries(ZygoteGate PRIVATE zygate_plugin_shared)
set_target_properties(ZygoteGate PROPERTIES FOLDER "ZYGOTE")

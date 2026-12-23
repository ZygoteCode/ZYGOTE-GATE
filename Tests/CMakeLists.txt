include(Catch)

# ------------------------------------------------------------------------------
#  DSP tests: unit + regression + performance tests of the JUCE-independent library
# ------------------------------------------------------------------------------
add_executable(zygate_tests
    Support/AllocationCounter.cpp
    Unit/SmokeTests.cpp
    Unit/PrimitivesTests.cpp
    Unit/BaselineTests.cpp
    Unit/ZscaTests.cpp
    Unit/NeuralTests.cpp
)
target_compile_definitions(zygate_tests PRIVATE ZYGOTE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/Data")
target_include_directories(zygate_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(zygate_tests PRIVATE zygote_gate_dsp Catch2::Catch2WithMain)
zygote_apply_compiler_options(zygate_tests)
set_target_properties(zygate_tests PROPERTIES FOLDER "ZYGOTE/Tests")
catch_discover_tests(zygate_tests DISCOVERY_MODE PRE_TEST)

# ------------------------------------------------------------------------------
#  Plugin integration tests: processor, parameters, state, bus layouts (JUCE side)
# ------------------------------------------------------------------------------
if (ZYGOTE_BUILD_PLUGIN)
    add_executable(zygate_plugin_tests
        Integration/PluginProcessorTests.cpp
        Integration/PresetTests.cpp
    )
    target_link_libraries(zygate_plugin_tests PRIVATE zygate_plugin_shared Catch2::Catch2WithMain)
    set_target_properties(zygate_plugin_tests PROPERTIES FOLDER "ZYGOTE/Tests")
    catch_discover_tests(zygate_plugin_tests DISCOVERY_MODE PRE_TEST)

    # Real VST3 hosting of the built bundle (JUCE's VST3 host implementation).
    add_executable(zygate_vst3_host_tests Integration/Vst3HostTests.cpp)
    target_compile_definitions(zygate_vst3_host_tests PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=0
        ZYGOTE_VST3_PATH="${CMAKE_BINARY_DIR}/Source/ZygoteGate_artefacts/$<CONFIG>/VST3/ZYGOTE GATE.vst3")
    target_link_libraries(zygate_vst3_host_tests PRIVATE
        juce::juce_audio_processors juce::juce_recommended_config_flags Catch2::Catch2WithMain)
    add_dependencies(zygate_vst3_host_tests ZygoteGate_VST3)
    set_target_properties(zygate_vst3_host_tests PROPERTIES FOLDER "ZYGOTE/Tests")
    catch_discover_tests(zygate_vst3_host_tests DISCOVERY_MODE PRE_TEST)
endif()

# zygate_render: offline renderer driven by the Python measurement harness (Analysis/Python).
add_executable(zygate_render
    RenderTool/Main.cpp
    RenderTool/WavFile.cpp
)
target_link_libraries(zygate_render PRIVATE zygote_gate_dsp)
zygote_apply_compiler_options(zygate_render)
set_target_properties(zygate_render PROPERTIES FOLDER "ZYGOTE")

# zygate_perf: CPU cost measurement of the DSP engine.
add_executable(zygate_perf PerfTool/Main.cpp)
target_link_libraries(zygate_perf PRIVATE zygote_gate_dsp)
zygote_apply_compiler_options(zygate_perf)
set_target_properties(zygate_perf PROPERTIES FOLDER "ZYGOTE")

# zygate_ui_snapshot: renders the editor off-screen to a PNG (UI review without a host).
if (ZYGOTE_BUILD_PLUGIN)
    add_executable(zygate_ui_snapshot UISnapshot/Main.cpp)
    target_link_libraries(zygate_ui_snapshot PRIVATE zygate_plugin_shared)
    set_target_properties(zygate_ui_snapshot PROPERTIES FOLDER "ZYGOTE")

    # zygate_host: VST3 host of the competitor comparison (renders any VST3 with parameters set by
    # name, latency compensated, and times its processing).
    add_executable(zygate_host CompareHost/Main.cpp RenderTool/WavFile.cpp)
    target_compile_definitions(zygate_host PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(zygate_host PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
    set_target_properties(zygate_host PROPERTIES FOLDER "ZYGOTE")
endif()

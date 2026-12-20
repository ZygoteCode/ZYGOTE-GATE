# zygote_gate_dsp: every piece of signal processing lives here, independent of JUCE and of any GUI.
# The plugin, the offline renderer and the tests all link this one library.

add_library(zygote_gate_dsp STATIC
    Core/DspInfo.cpp
    Limiter/LimiterEngine.cpp
    ZSCA/ZscaParameters.cpp
    ZSCA/ZscaStrategy.cpp
    ZSCA/ZscaProcessor.cpp
)

target_include_directories(zygote_gate_dsp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_features(zygote_gate_dsp PUBLIC cxx_std_20)
zygote_apply_compiler_options(zygote_gate_dsp)
set_target_properties(zygote_gate_dsp PROPERTIES FOLDER "ZYGOTE")

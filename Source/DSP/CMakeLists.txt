# zygote_gate_dsp: every piece of signal processing lives here, independent of JUCE and of any GUI.
# The plugin, the offline renderer and the tests all link this one library.

add_library(zygote_gate_dsp STATIC
    Core/DspInfo.cpp
    Core/Simd.cpp
    Core/SimdAvx.cpp
    Limiter/LimiterEngine.cpp
    Neural/NeuralModel.cpp
    Neural/NeuralNet.cpp
    Neural/NeuralStage.cpp
    Neural/NeuralStudio.cpp
    ZSCA/ZscaParameters.cpp
    ZSCA/ZscaStrategy.cpp
    ZSCA/ZscaProcessor.cpp
)

target_include_directories(zygote_gate_dsp PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_compile_features(zygote_gate_dsp PUBLIC cxx_std_20)
zygote_apply_compiler_options(zygote_gate_dsp)
# The AVX kernels (and only them) are compiled for AVX; they run only where the CPU supports it
# (run-time dispatch, Core/Simd.h). /arch:AVX, not AVX2: no FMA contraction, bit-identical to SSE2.
if (MSVC)
    set_source_files_properties(Core/SimdAvx.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX")
else()
    set_source_files_properties(Core/SimdAvx.cpp PROPERTIES COMPILE_OPTIONS "-mavx;-mno-fma")
endif()
set_target_properties(zygote_gate_dsp PROPERTIES FOLDER "ZYGOTE")

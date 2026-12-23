#pragma once

namespace zygote::dsp::simd
{
/** Run-time CPU dispatch of the SIMD kernels (docs/DSP_MATHEMATICS.md section 15).

    The AVX kernels live in SimdAvx.cpp, the only translation unit compiled with /arch:AVX (8-lane
    single precision, no FMA), which includes nothing but the intrinsics header so that no inline
    function compiled for AVX can be merged into the rest of the program. They keep the lane layout
    and the order of operations of the SSE2 kernels: every lane sums the same products in the same
    order and the lanes are reduced the same way, so both paths give bit-identical results and the
    output never depends on the CPU it runs on (tested). */
namespace detail
{
    extern bool avxActive;
}

/** True if the CPU supports AVX and the operating system saves the YMM state. */
bool cpuSupportsAvx() noexcept;

/** Enables or disables the AVX kernels (default: enabled where supported); for tests and
    measurements. Not thread-safe against running audio: call before processing. */
void setAvxEnabled (bool enabled) noexcept;

inline bool avxActive() noexcept { return detail::avxActive; }

/** Dot products with n a multiple of 8, eight lanes: lane j sums a[i] b[i] for i = j, j + 8, ...
    in order, the lanes are folded (j + j + 4), then (0 + 2) + (1 + 3): the order of the SSE2 kernel
    of PolyphaseInterpolatorF::dot, which uses two 4-lane accumulators. */
float dotAvx (const float* a, const float* b, int n) noexcept;

/** out[r] = dot (a + r * stride, b, n) for r = 0 .. count - 1 (count <= 8); b is loaded once per
    8 lanes for all rows. Each row gives exactly dotAvx's result. */
void dotRowsAvx (const float* a, int stride, int count, const float* b, int n, float* out) noexcept;

/** out[j] += sum_i a[i] rows[i * stride + j] for j < 32, skipping a[i] == 0: the product of the network (Neural/NeuralMath.h), with the
    additions of every number in the order of the SSE2 kernel. */
void combine32Avx (const float* a, const float* rows, int stride, int count, float* out) noexcept;

} // namespace zygote::dsp::simd

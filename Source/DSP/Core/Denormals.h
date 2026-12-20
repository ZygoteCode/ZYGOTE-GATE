#pragma once

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
 #include <xmmintrin.h>
 #define ZYGOTE_HAS_SSE_CSR 1
#else
 #define ZYGOTE_HAS_SSE_CSR 0
#endif

namespace zygote::dsp
{
/** RAII guard enabling flush-to-zero (FTZ) and denormals-are-zero (DAZ) for the current thread,
    restoring the previous control word on destruction. Decaying recursive filters otherwise
    produce subnormal numbers that can cost up to ~100x per operation on x86 CPUs. */
class ScopedFlushDenormals
{
public:
    ScopedFlushDenormals() noexcept
    {
#if ZYGOTE_HAS_SSE_CSR
        previous = _mm_getcsr();
        _mm_setcsr (previous | 0x8040u); // FTZ (bit 15) | DAZ (bit 6)
#endif
    }

    ~ScopedFlushDenormals() noexcept
    {
#if ZYGOTE_HAS_SSE_CSR
        _mm_setcsr (previous);
#endif
    }

    ScopedFlushDenormals (const ScopedFlushDenormals&) = delete;
    ScopedFlushDenormals& operator= (const ScopedFlushDenormals&) = delete;

private:
#if ZYGOTE_HAS_SSE_CSR
    unsigned int previous = 0;
#endif
};

} // namespace zygote::dsp

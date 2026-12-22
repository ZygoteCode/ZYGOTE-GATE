#include "DSP/Core/Simd.h"

#if defined(_M_X64) || defined(__x86_64__)
    #if defined(_MSC_VER)
        #include <intrin.h>
    #else
        #include <cpuid.h>
        #include <immintrin.h>
    #endif
#endif

#include <cstdlib>

namespace zygote::dsp::simd
{
bool cpuSupportsAvx() noexcept
{
#if defined(_M_X64) || defined(__x86_64__)
    unsigned int ecx = 0;
   #if defined(_MSC_VER)
    int r[4] {};
    __cpuid (r, 1);
    ecx = (unsigned int) r[2];
   #else
    unsigned int eax = 0, ebx = 0, edx = 0;
    if (! __get_cpuid (1, &eax, &ebx, &ecx, &edx))
        return false;
   #endif
    const bool osxsave = (ecx & (1u << 27)) != 0;
    const bool avx = (ecx & (1u << 28)) != 0;
    if (! (osxsave && avx))
        return false;
    // the operating system must save the XMM (bit 1) and YMM (bit 2) state
    return (_xgetbv (0) & 0x6) == 0x6;
#else
    return false;
#endif
}

namespace
{
    bool initialState() noexcept
    {
        // ZYGOTE_NO_AVX=1 forces the SSE2 kernels (measurements, bug reports)
        bool forcedOff = false;
   #if defined(_MSC_VER)
        char* value = nullptr;
        std::size_t length = 0;
        if (_dupenv_s (&value, &length, "ZYGOTE_NO_AVX") == 0 && value != nullptr)
        {
            forcedOff = value[0] == '1';
            std::free (value);
        }
   #else
        if (const char* e = std::getenv ("ZYGOTE_NO_AVX"); e != nullptr)
            forcedOff = e[0] == '1';
   #endif
        return ! forcedOff && cpuSupportsAvx();
    }
} // namespace

namespace detail
{
    bool avxActive = initialState();
}

void setAvxEnabled (bool enabled) noexcept
{
    detail::avxActive = enabled && cpuSupportsAvx();
}

} // namespace zygote::dsp::simd

#include "platform/cpu_features.hpp"

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#endif

namespace bg3
{
CpuFeatures detect_cpu_features() noexcept
{
    CpuFeatures features{};

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    int registers[4]{};
    __cpuid(registers, 0);
    const int maxLeaf = registers[0];

    if (maxLeaf >= 1)
    {
        __cpuidex(registers, 1, 0);
        const unsigned int ecx = static_cast<unsigned int>(registers[2]);
        const unsigned int edx = static_cast<unsigned int>(registers[3]);

        features.sse2 = (edx & (1U << 26U)) != 0;

        const bool cpuHasAvx = (ecx & (1U << 28U)) != 0;
        const bool osHasXsave = (ecx & (1U << 27U)) != 0;

        unsigned long long xcr0 = 0;
        if (osHasXsave)
        {
            xcr0 = _xgetbv(0);
        }

        const bool osSavesAvxState = (xcr0 & 0x6ULL) == 0x6ULL;
        features.avx = cpuHasAvx && osHasXsave && osSavesAvxState;
        features.fma3 = features.avx && (ecx & (1U << 12U)) != 0;

        if (maxLeaf >= 7 && features.avx)
        {
            __cpuidex(registers, 7, 0);
            const unsigned int ebx = static_cast<unsigned int>(registers[1]);

            features.avx2 = (ebx & (1U << 5U)) != 0;

            constexpr unsigned long long kAvx512StateMask = 0xE6ULL;
            const bool osSavesAvx512State =
                (xcr0 & kAvx512StateMask) == kAvx512StateMask;
            features.avx512f =
                osSavesAvx512State && (ebx & (1U << 16U)) != 0;
        }
    }

#elif (defined(__GNUC__) || defined(__clang__)) && \
      (defined(__x86_64__) || defined(__i386__))
    __builtin_cpu_init();
    features.sse2 = __builtin_cpu_supports("sse2");
    features.avx = __builtin_cpu_supports("avx");
    features.avx2 = __builtin_cpu_supports("avx2");
    features.fma3 = __builtin_cpu_supports("fma");
    features.avx512f = __builtin_cpu_supports("avx512f");

#elif defined(__aarch64__) || defined(_M_ARM64) || defined(__ARM_NEON)
    features.neon = true;
#endif

    return features;
}
} // namespace bg3

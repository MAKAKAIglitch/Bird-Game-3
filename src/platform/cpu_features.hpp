#pragma once

namespace bg3
{
struct CpuFeatures
{
    bool sse2 = false;
    bool avx = false;
    bool avx2 = false;
    bool fma3 = false;
    bool avx512f = false;
    bool neon = false;
};

// Detects CPU features that are safe to execute, including OS-managed vector state.
CpuFeatures detect_cpu_features() noexcept;
} // namespace bg3

#pragma once

#include "simulation/aerodynamics.hpp"

#include <array>
#include <cstdint>

namespace bg3::renderer
{
struct DebugLineVertex
{
    float position[3]{};
    float color[3]{};
};

static_assert(sizeof(DebugLineVertex) == sizeof(float) * 6U);

struct DebugForceBatch
{
    std::array<DebugLineVertex, 8> vertices{};
    std::uint32_t vertex_count = 0;
};

// Produces world-space Lift, Drag, Thrust, and Weight line segments.
// A non-finite force skips only its own segment; an invalid origin or scale
// produces an empty batch.
[[nodiscard]] DebugForceBatch make_debug_force_batch(
    const simulation::Vec3& origin_m,
    const simulation::AeroTelemetry& telemetry,
    float scale_m_per_newton) noexcept;
} // namespace bg3::renderer

#include "renderer/debug_forces.hpp"

#include <array>
#include <cstddef>
#include <cmath>

namespace bg3::renderer
{
DebugForceBatch make_debug_force_batch(
    const simulation::Vec3& origin_m,
    const simulation::AeroTelemetry& telemetry,
    float scale_m_per_newton) noexcept
{
    DebugForceBatch batch{};
    if (!std::isfinite(origin_m.x) || !std::isfinite(origin_m.y) ||
        !std::isfinite(origin_m.z) || !std::isfinite(scale_m_per_newton) ||
        scale_m_per_newton < 0.0F)
    {
        return batch;
    }

    constexpr std::array<std::array<float, 3>, 4> colors{{
        {0.25F, 0.95F, 0.45F}, // Lift: green
        {1.00F, 0.38F, 0.20F}, // Drag: orange-red
        {0.25F, 0.60F, 1.00F}, // Thrust: blue
        {0.95F, 0.78F, 0.28F}  // Weight: yellow
    }};
    const std::array<simulation::Vec3, 4> forces{
        telemetry.lift_force_n,
        telemetry.drag_force_n,
        telemetry.thrust_force_n,
        telemetry.weight_force_n
    };

    for (std::size_t index = 0; index < forces.size(); ++index)
    {
        const simulation::Vec3& force = forces[index];
        const float startX = static_cast<float>(origin_m.x);
        const float startY = static_cast<float>(origin_m.y);
        const float startZ = static_cast<float>(origin_m.z);
        const float endX = static_cast<float>(
            origin_m.x + force.x * static_cast<double>(scale_m_per_newton));
        const float endY = static_cast<float>(
            origin_m.y + force.y * static_cast<double>(scale_m_per_newton));
        const float endZ = static_cast<float>(
            origin_m.z + force.z * static_cast<double>(scale_m_per_newton));

        if (!std::isfinite(force.x) || !std::isfinite(force.y) ||
            !std::isfinite(force.z) || !std::isfinite(startX) ||
            !std::isfinite(startY) || !std::isfinite(startZ) ||
            !std::isfinite(endX) || !std::isfinite(endY) ||
            !std::isfinite(endZ))
        {
            continue;
        }

        const auto& color = colors[index];
        const std::uint32_t first = batch.vertex_count;
        batch.vertices[first] = {
            {startX, startY, startZ}, {color[0], color[1], color[2]}
        };
        batch.vertices[first + 1U] = {
            {endX, endY, endZ}, {color[0], color[1], color[2]}
        };
        batch.vertex_count += 2U;
    }

    return batch;
}
} // namespace bg3::renderer

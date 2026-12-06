#include "renderer/debug_forces.hpp"

#include <cmath>
#include <iostream>
#include <limits>

namespace
{
bool require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "Debug force test failed: " << message << '\n';
        return false;
    }
    return true;
}

bool near(float actual, float expected, float tolerance = 1.0e-5F)
{
    return std::abs(actual - expected) <= tolerance;
}

bool test_builds_four_colored_force_segments()
{
    bg3::simulation::AeroTelemetry telemetry{};
    telemetry.lift_force_n = {0.0, 0.0, 4.0};
    telemetry.drag_force_n = {-2.0, 0.0, 0.0};
    telemetry.thrust_force_n = {3.0, 0.0, 0.0};
    telemetry.weight_force_n = {0.0, 0.0, -3.5};

    const auto batch = bg3::renderer::make_debug_force_batch(
        {10.0, 20.0, 30.0}, telemetry, 0.25F);

    if (!require(batch.vertex_count == 8,
                 "four valid forces should produce eight line vertices"))
    {
        return false;
    }

    return require(near(batch.vertices[0].position[0], 10.0F) &&
                   near(batch.vertices[0].position[1], 20.0F) &&
                   near(batch.vertices[0].position[2], 30.0F),
                   "Lift should start at the bird position") &&
           require(near(batch.vertices[1].position[2], 31.0F),
                   "Lift endpoint should use force times display scale") &&
           require(near(batch.vertices[3].position[0], 9.5F),
                   "Drag endpoint should point against forward motion") &&
           require(near(batch.vertices[5].position[0], 10.75F),
                   "Thrust endpoint should point forward") &&
           require(near(batch.vertices[7].position[2], 29.125F),
                   "Weight endpoint should point downward") &&
           require(near(batch.vertices[0].color[1], 0.95F) &&
                   near(batch.vertices[3].color[0], 1.0F) &&
                   near(batch.vertices[5].color[2], 1.0F) &&
                   near(batch.vertices[7].color[0], 0.95F),
                   "force types should have distinct documented colors");
}

bool test_non_finite_force_skips_only_its_segment()
{
    bg3::simulation::AeroTelemetry telemetry{};
    telemetry.lift_force_n = {0.0, 0.0, 1.0};
    telemetry.drag_force_n = {
        std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0
    };
    telemetry.thrust_force_n = {2.0, 0.0, 0.0};
    telemetry.weight_force_n = {0.0, 0.0, -2.0};

    const auto batch = bg3::renderer::make_debug_force_batch(
        {1.0, 2.0, 3.0}, telemetry, 0.5F);

    return require(batch.vertex_count == 6,
                   "one invalid force should skip one segment only") &&
           require(near(batch.vertices[2].position[0], 1.0F) &&
                   near(batch.vertices[3].position[0], 2.0F),
                   "Thrust should follow the skipped Drag segment in the compact output");
}

bool test_invalid_origin_or_scale_returns_empty_batch()
{
    bg3::simulation::AeroTelemetry telemetry{};
    telemetry.lift_force_n = {0.0, 0.0, 1.0};

    const auto invalid_origin = bg3::renderer::make_debug_force_batch(
        {std::numeric_limits<double>::infinity(), 0.0, 0.0},
        telemetry,
        0.25F);
    const auto invalid_scale = bg3::renderer::make_debug_force_batch(
        {0.0, 0.0, 0.0},
        telemetry,
        std::numeric_limits<float>::quiet_NaN());
    const auto negative_scale = bg3::renderer::make_debug_force_batch(
        {0.0, 0.0, 0.0}, telemetry, -1.0F);

    return require(invalid_origin.vertex_count == 0,
                   "non-finite origin should produce no vertices") &&
           require(invalid_scale.vertex_count == 0,
                   "non-finite scale should produce no vertices") &&
           require(negative_scale.vertex_count == 0,
                   "negative display scale should produce no vertices");
}
} // namespace

int main()
{
    if (!test_builds_four_colored_force_segments() ||
        !test_non_finite_force_skips_only_its_segment() ||
        !test_invalid_origin_or_scale_returns_empty_batch())
    {
        return 1;
    }

    std::cout << "All debug force tests passed.\n";
    return 0;
}

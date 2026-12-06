#pragma once

#include <array>

namespace bg3::renderer
{
using Matrix4f = std::array<float, 16>;

// A bounded sinusoidal angle for the debug wing rig. wingbeat_amount is [0, 1].
[[nodiscard]] float wing_flap_angle(
    double phase_rad,
    double wingbeat_amount) noexcept;

// Applies a rotation about the selected wing root in bird-local coordinates,
// then composes that local transform with the bird's world model matrix.
[[nodiscard]] Matrix4f make_wing_model_matrix(
    const Matrix4f& bird_model,
    float side,
    float flap_angle_rad) noexcept;
} // namespace bg3::renderer

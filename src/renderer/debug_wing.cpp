#include "renderer/debug_wing.hpp"

#include <algorithm>
#include <cmath>

namespace bg3::renderer
{
namespace
{
constexpr float kMaximumFlapAngle = 0.72F;
constexpr float kWingRootX = 0.20F;
constexpr float kWingRootY = 0.16F;
constexpr float kWingRootZ = 0.10F;

Matrix4f multiply(const Matrix4f& a, const Matrix4f& b) noexcept
{
    Matrix4f result{};
    for (int column = 0; column < 4; ++column)
    {
        for (int row = 0; row < 4; ++row)
        {
            for (int inner = 0; inner < 4; ++inner)
            {
                result[static_cast<std::size_t>(column * 4 + row)] +=
                    a[static_cast<std::size_t>(inner * 4 + row)] *
                    b[static_cast<std::size_t>(column * 4 + inner)];
            }
        }
    }
    return result;
}
} // namespace

float wing_flap_angle(double phase_rad, double wingbeat_amount) noexcept
{
    if (!std::isfinite(phase_rad) || !std::isfinite(wingbeat_amount))
    {
        return 0.0F;
    }

    const double amount = std::clamp(wingbeat_amount, 0.0, 1.0);
    const double angle = std::sin(phase_rad) *
                         static_cast<double>(kMaximumFlapAngle) * amount;
    if (!std::isfinite(angle))
    {
        return 0.0F;
    }
    return static_cast<float>(angle);
}

Matrix4f make_wing_model_matrix(
    const Matrix4f& bird_model,
    float side,
    float flap_angle_rad) noexcept
{
    if (!std::isfinite(side) || !std::isfinite(flap_angle_rad))
    {
        return bird_model;
    }

    const float signed_side = side < 0.0F ? -1.0F : 1.0F;
    const float angle = signed_side * flap_angle_rad;
    const float cosine = std::cos(angle);
    const float sine = std::sin(angle);
    const float pivot_y = signed_side * kWingRootY;

    Matrix4f local{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, cosine, sine, 0.0F,
        0.0F, -sine, cosine, 0.0F,
        0.0F,
        pivot_y - cosine * pivot_y + sine * kWingRootZ,
        kWingRootZ - sine * pivot_y - cosine * kWingRootZ,
        1.0F
    };

    // Rotation is about the x-axis. The local pivot's x coordinate is
    // unchanged, so no additional x translation is needed.
    static_cast<void>(kWingRootX);
    return multiply(bird_model, local);
}
} // namespace bg3::renderer

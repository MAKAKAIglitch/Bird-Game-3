#include "renderer/debug_wing.hpp"

#include <cmath>
#include <cstddef>
#include <iostream>
#include <limits>

namespace
{
bool require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "Debug wing test failed: " << message << '\n';
        return false;
    }
    return true;
}

bool near(float actual, float expected, float tolerance = 1.0e-5F)
{
    return std::abs(actual - expected) <= tolerance;
}

bg3::renderer::Matrix4f identity()
{
    return {
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F
    };
}

bool test_flap_angle_is_bounded_and_disabled_at_zero_input()
{
    constexpr double half_pi = 1.5707963267948966;
    const float maximum = bg3::renderer::wing_flap_angle(half_pi, 1.0);
    const float disabled = bg3::renderer::wing_flap_angle(half_pi, 0.0);
    const float clamped = bg3::renderer::wing_flap_angle(half_pi, 4.0);
    const float invalid = bg3::renderer::wing_flap_angle(
        std::numeric_limits<double>::quiet_NaN(), 1.0);

    return require(maximum > 0.70F && maximum < 0.73F,
                   "full input should reach the configured flap amplitude") &&
           require(near(disabled, 0.0F), "zero input should return wings to neutral") &&
           require(near(clamped, maximum), "input above one should be clamped") &&
           require(near(invalid, 0.0F), "non-finite phase should be rejected");
}

bool test_neutral_wing_transform_matches_bird_model()
{
    const auto bird = identity();
    const auto left = bg3::renderer::make_wing_model_matrix(bird, -1.0F, 0.0F);
    const auto right = bg3::renderer::make_wing_model_matrix(bird, 1.0F, 0.0F);

    for (std::size_t index = 0; index < bird.size(); ++index)
    {
        if (!near(left[index], bird[index]) || !near(right[index], bird[index]))
        {
            return require(false, "zero flap should preserve the base bird transform");
        }
    }
    return true;
}

bool test_wing_root_remains_stationary_while_flapping()
{
    const auto bird = identity();
    constexpr float side = -1.0F;
    const auto wing = bg3::renderer::make_wing_model_matrix(bird, side, 0.65F);
    const float root_y = side * 0.16F;
    const float root_z = 0.10F;

    const float x = wing[0] * 0.20F + wing[4] * root_y +
                    wing[8] * root_z + wing[12];
    const float y = wing[1] * 0.20F + wing[5] * root_y +
                    wing[9] * root_z + wing[13];
    const float z = wing[2] * 0.20F + wing[6] * root_y +
                    wing[10] * root_z + wing[14];

    return require(near(x, 0.20F) && near(y, root_y) && near(z, root_z),
                   "wing root pivot should not move during flap rotation");
}

bool test_opposite_wings_move_symmetrically()
{
    const auto bird = identity();
    const auto left = bg3::renderer::make_wing_model_matrix(bird, -1.0F, 0.5F);
    const auto right = bg3::renderer::make_wing_model_matrix(bird, 1.0F, 0.5F);

    // Check each side's outer point at y=+/-1.5, z=0.3. Symmetric flap
    // should move both tips in the same vertical direction.
    const float left_z = left[6] * -1.5F + left[10] * 0.3F + left[14];
    const float right_z = right[6] * 1.5F + right[10] * 0.3F + right[14];
    return require(left_z > 0.3F && right_z > 0.3F,
                   "both wing tips should move upward together during upstroke");
}
} // namespace

int main()
{
    if (!test_flap_angle_is_bounded_and_disabled_at_zero_input() ||
        !test_neutral_wing_transform_matches_bird_model() ||
        !test_wing_root_remains_stationary_while_flapping() ||
        !test_opposite_wings_move_symmetrically())
    {
        return 1;
    }

    std::cout << "All debug wing tests passed.\n";
    return 0;
}

#include "animation/leg_ik.hpp"

#include <cmath>
#include <iostream>
#include <limits>

namespace
{
bool require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "Leg IK test failed: " << message << '\n';
    }
    return condition;
}

bool close(double a, double b, double epsilon = 1.0e-8)
{
    return std::abs(a - b) <= epsilon;
}

bool test_reachable_target_and_foot_alignment()
{
    const bg3::animation::LegIkTarget target{0.02, -0.16, 0.12};
    const auto pose = bg3::animation::solve_two_bone_leg_ik(
        target, 0.10, 0.10);
    if (!require(pose.success && pose.target_reachable,
                 "normal ground target should be reachable"))
        return false;
    if (!require(pose.knee_flexion_rad > 0.0,
                 "positive bend direction should flex the knee"))
        return false;
    return require(close(
        pose.hip_pitch_rad + pose.knee_flexion_rad +
            pose.ankle_pitch_rad,
        target.ground_pitch_rad),
        "ankle should counter hip and knee so the foot follows ground pitch");
}

bool test_mirrored_knee_bend()
{
    const bg3::animation::LegIkTarget target{0.0, -0.15, 0.0};
    const auto left = bg3::animation::solve_two_bone_leg_ik(
        target, 0.09, 0.09, 1);
    const auto right = bg3::animation::solve_two_bone_leg_ik(
        target, 0.09, 0.09, -1);
    return require(left.success && right.success &&
                   close(left.knee_flexion_rad, -right.knee_flexion_rad),
                   "opposite legs should support mirrored bend directions");
}

bool test_unreachable_targets_are_safely_clamped()
{
    const auto too_far = bg3::animation::solve_two_bone_leg_ik(
        {0.0, -1.0, 0.0}, 0.10, 0.10);
    const auto too_close = bg3::animation::solve_two_bone_leg_ik(
        {0.0, 0.0, 0.0}, 0.12, 0.08);
    return require(too_far.success && !too_far.target_reachable &&
                   too_far.solved_reach_m < 0.201,
                   "overextended leg should clamp to maximum reach") &&
           require(too_close.success && !too_close.target_reachable &&
                   too_close.solved_reach_m > 0.039,
                   "folded leg should clamp away from the singular zero reach");
}

bool test_invalid_inputs_are_rejected()
{
    const auto nan_target = bg3::animation::solve_two_bone_leg_ik(
        {std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0},
        0.1, 0.1);
    const auto zero_length = bg3::animation::solve_two_bone_leg_ik(
        {0.0, -0.1, 0.0}, 0.0, 0.1);
    const auto invalid_side = bg3::animation::solve_two_bone_leg_ik(
        {0.0, -0.1, 0.0}, 0.1, 0.1, 0);
    const auto degenerate_segments = bg3::animation::solve_two_bone_leg_ik(
        {0.0, -1.0e-8, 0.0}, 1.0e-8, 1.0e-8);
    return require(!nan_target.success && !zero_length.success &&
                   !invalid_side.success && !degenerate_segments.success,
                   "non-finite inputs, zero segments, and invalid bend sides must fail");
}
} // namespace

int main()
{
    if (!test_reachable_target_and_foot_alignment() ||
        !test_mirrored_knee_bend() ||
        !test_unreachable_targets_are_safely_clamped() ||
        !test_invalid_inputs_are_rejected())
    {
        return 1;
    }
    std::cout << "Leg IK tests passed.\n";
    return 0;
}

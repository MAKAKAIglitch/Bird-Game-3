#pragma once

#include <algorithm>
#include <cmath>

namespace bg3::animation
{
struct LegIkTarget
{
    double x_m = 0.0;
    double z_m = 0.0;
    // Desired world-space foot pitch. Zero keeps the foot level on flat ground.
    double ground_pitch_rad = 0.0;
};

struct TwoBoneLegPose
{
    bool success = false;
    bool target_reachable = false;
    double hip_pitch_rad = 0.0;
    double knee_flexion_rad = 0.0;
    double ankle_pitch_rad = 0.0;
    double solved_reach_m = 0.0;
};

// Solves a planar two-segment leg in the bird's sagittal (forward/up) plane.
// Angles are relative joint rotations in radians. bend_direction must be +1
// or -1 so left/right legs can use mirrored knee bend directions.
inline TwoBoneLegPose solve_two_bone_leg_ik(
    const LegIkTarget& target,
    double upper_leg_length_m,
    double lower_leg_length_m,
    int bend_direction = 1) noexcept
{
    TwoBoneLegPose result{};
    if (!std::isfinite(target.x_m) ||
        !std::isfinite(target.z_m) ||
        !std::isfinite(target.ground_pitch_rad) ||
        !std::isfinite(upper_leg_length_m) ||
        !std::isfinite(lower_leg_length_m) ||
        upper_leg_length_m <= 0.0 ||
        lower_leg_length_m <= 0.0 ||
        (bend_direction != -1 && bend_direction != 1))
    {
        return result;
    }

    constexpr double kMinimumReach = 1.0e-6;
    const double minimum_reach =
        std::max(kMinimumReach,
                 std::abs(upper_leg_length_m - lower_leg_length_m) + kMinimumReach);
    const double maximum_reach =
        upper_leg_length_m + lower_leg_length_m - kMinimumReach;
    if (!std::isfinite(maximum_reach) || maximum_reach <= minimum_reach)
    {
        return result;
    }
    const double requested_reach = std::hypot(target.x_m, target.z_m);
    const double solved_reach = std::clamp(
        requested_reach, minimum_reach, maximum_reach);
    if (!std::isfinite(solved_reach))
    {
        return result;
    }

    const double cosine_knee = std::clamp(
        (upper_leg_length_m * upper_leg_length_m +
         lower_leg_length_m * lower_leg_length_m -
         solved_reach * solved_reach) /
            (2.0 * upper_leg_length_m * lower_leg_length_m),
        -1.0, 1.0);
    const double internal_knee = std::acos(cosine_knee);
    const double knee_flexion =
        static_cast<double>(bend_direction) * (3.14159265358979323846 - internal_knee);
    const double target_angle = requested_reach > kMinimumReach
        ? std::atan2(target.z_m, target.x_m)
        : -1.57079632679489661923;
    const double hip_offset = std::atan2(
        lower_leg_length_m * std::sin(knee_flexion),
        upper_leg_length_m + lower_leg_length_m * std::cos(knee_flexion));
    const double hip_pitch = target_angle - hip_offset;
    const double ankle_pitch =
        target.ground_pitch_rad - hip_pitch - knee_flexion;

    if (!std::isfinite(hip_pitch) ||
        !std::isfinite(knee_flexion) ||
        !std::isfinite(ankle_pitch))
    {
        return result;
    }

    result.success = true;
    result.target_reachable =
        requested_reach >= minimum_reach &&
        requested_reach <= maximum_reach;
    result.hip_pitch_rad = hip_pitch;
    result.knee_flexion_rad = knee_flexion;
    result.ankle_pitch_rad = ankle_pitch;
    result.solved_reach_m = solved_reach;
    return result;
}
} // namespace bg3::animation

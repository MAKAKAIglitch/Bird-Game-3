#pragma once

#include "assets/gltf_asset.hpp"

#include <cstddef>
#include <cstdint>

namespace bg3::assets
{
enum class GltfFlightAnimationRole : std::uint8_t
{
    idle,
    flap,
    glide,
    stall,
    ground_walk,
    takeoff,
    landing
};

inline constexpr std::size_t kNoGltfAnimation =
    static_cast<std::size_t>(-1);

struct GltfFlightAnimationClips
{
    std::size_t idle = kNoGltfAnimation;
    std::size_t flap = kNoGltfAnimation;
    std::size_t glide = kNoGltfAnimation;
    std::size_t stall = kNoGltfAnimation;
    std::size_t ground_walk = kNoGltfAnimation;
    std::size_t takeoff = kNoGltfAnimation;
    std::size_t landing = kNoGltfAnimation;

    [[nodiscard]] std::size_t for_role(GltfFlightAnimationRole role) const noexcept;
};

// Finds clips by conventional names such as idle_loop, flap_cycle, glide,
// stall, takeoff, and landing. Prefixes like "pigeon_" are accepted.
[[nodiscard]] GltfFlightAnimationClips discover_gltf_flight_animation_clips(
    const GltfMeshData& mesh);

class GltfFlightAnimator
{
public:
    explicit GltfFlightAnimator(
        GltfFlightAnimationClips clips = {}) noexcept;

    // Evaluates the requested semantic state and cross-fades from the last
    // rendered pose. Flap playback is phase-locked to the flight simulation;
    // idle/glide/stall clips loop, while takeoff/landing play once and hold
    // their final pose. Missing clips resolve to bind pose.
    // Ground-walk playback follows signed forward speed relative to 1 m/s (capped at 3x);
    // negative speed plays the gait backwards for reverse taxi movement.
    // Delta time is clamped to 0.1 seconds to bound transition jumps.
    [[nodiscard]] GltfAnimationPoseResult update(
        const GltfMeshData& mesh,
        const GltfAnimationPoseResult& bind_pose,
        GltfFlightAnimationRole role,
        double delta_time_s,
        double wingbeat_phase_rad,
        double wingbeat_amount,
        double ground_forward_speed_mps = 1.0);

    [[nodiscard]] bool one_shot_finished() const noexcept;
    void reset() noexcept;

private:
    GltfFlightAnimationClips clips_{};
    GltfFlightAnimationRole active_role_ = GltfFlightAnimationRole::idle;
    GltfAnimationPoseResult transition_from_pose_{};
    GltfAnimationPoseResult current_pose_{};
    double transition_elapsed_s_ = 0.0;
    double clip_elapsed_s_ = 0.0;
    bool one_shot_finished_ = false;
    bool initialized_ = false;
};
} // namespace bg3::assets

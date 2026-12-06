#include "assets/gltf_flight_animator.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <utility>

namespace bg3::assets
{
namespace
{
constexpr double kTransitionDurationSeconds = 0.20;
constexpr double kMaximumDeltaSeconds = 0.10;
constexpr double kGroundWalkReferenceSpeedMps = 1.0;
constexpr double kMaximumGroundWalkPlaybackRate = 3.0;
constexpr double kTwoPi = 6.28318530717958647692;

std::string normalize_clip_name(const std::string& name)
{
    std::string normalized;
    normalized.reserve(name.size());
    for (const unsigned char character : name)
    {
        if (std::isalnum(character) != 0)
        {
            normalized.push_back(static_cast<char>(std::tolower(character)));
        }
    }
    return normalized;
}

bool matches_alias(const std::string& normalized, const char* alias)
{
    const std::string candidate{alias};
    if (normalized == candidate)
    {
        return true;
    }
    return normalized.size() > candidate.size() &&
           normalized.compare(
               normalized.size() - candidate.size(),
               candidate.size(),
               candidate) == 0;
}

bool matches_any(
    const std::string& normalized,
    const std::array<const char*, 4>& aliases)
{
    return std::any_of(
        aliases.begin(),
        aliases.end(),
        [&normalized](const char* alias)
        {
            return matches_alias(normalized, alias);
        });
}

GltfAnimationPoseResult make_error(const char* message)
{
    GltfAnimationPoseResult result{};
    result.error = message;
    return result;
}
} // namespace

std::size_t GltfFlightAnimationClips::for_role(
    GltfFlightAnimationRole role) const noexcept
{
    switch (role)
    {
    case GltfFlightAnimationRole::idle:
        return idle;
    case GltfFlightAnimationRole::flap:
        return flap;
    case GltfFlightAnimationRole::glide:
        return glide;
    case GltfFlightAnimationRole::stall:
        return stall;
    case GltfFlightAnimationRole::ground_walk:
        return ground_walk;
    case GltfFlightAnimationRole::takeoff:
        return takeoff;
    case GltfFlightAnimationRole::landing:
        return landing;
    }
    return kNoGltfAnimation;
}

GltfFlightAnimationClips discover_gltf_flight_animation_clips(
    const GltfMeshData& mesh)
{
    constexpr std::array<const char*, 4> idle_aliases{
        "idle", "idleloop", "rest", "standing"
    };
    constexpr std::array<const char*, 4> flap_aliases{
        "flap", "flapcycle", "flapping", "flyflap"
    };
    constexpr std::array<const char*, 4> glide_aliases{
        "glide", "glideloop", "gliding", "soar"
    };
    constexpr std::array<const char*, 4> stall_aliases{
        "stall", "stalled", "stalling", "stallloop"
    };
    constexpr std::array<const char*, 4> ground_walk_aliases{
        "groundwalk", "walk", "walking", "taxi"
    };
    constexpr std::array<const char*, 4> takeoff_aliases{
        "takeoff", "takeoffloop", "launch", "liftoff"
    };
    constexpr std::array<const char*, 4> landing_aliases{
        "landing", "landingloop", "touchdown", "landed"
    };

    GltfFlightAnimationClips result{};
    for (std::size_t index = 0; index < mesh.animations.size(); ++index)
    {
        const std::string normalized =
            normalize_clip_name(mesh.animations[index].name);
        if (result.idle == kNoGltfAnimation &&
            matches_any(normalized, idle_aliases))
        {
            result.idle = index;
        }
        if (result.flap == kNoGltfAnimation &&
            matches_any(normalized, flap_aliases))
        {
            result.flap = index;
        }
        if (result.glide == kNoGltfAnimation &&
            matches_any(normalized, glide_aliases))
        {
            result.glide = index;
        }
        if (result.stall == kNoGltfAnimation &&
            matches_any(normalized, stall_aliases))
        {
            result.stall = index;
        }
        if (result.ground_walk == kNoGltfAnimation &&
            matches_any(normalized, ground_walk_aliases))
        {
            result.ground_walk = index;
        }
        if (result.takeoff == kNoGltfAnimation &&
            matches_any(normalized, takeoff_aliases))
        {
            result.takeoff = index;
        }
        if (result.landing == kNoGltfAnimation &&
            matches_any(normalized, landing_aliases))
        {
            result.landing = index;
        }
    }
    return result;
}

GltfFlightAnimator::GltfFlightAnimator(
    GltfFlightAnimationClips clips) noexcept
    : clips_(clips)
{
}

GltfAnimationPoseResult GltfFlightAnimator::update(
    const GltfMeshData& mesh,
    const GltfAnimationPoseResult& bind_pose,
    GltfFlightAnimationRole role,
    double delta_time_s,
    double wingbeat_phase_rad,
    double wingbeat_amount,
    double ground_forward_speed_mps)
{
    if (!bind_pose.success ||
        !std::isfinite(delta_time_s) ||
        delta_time_s < 0.0 ||
        !std::isfinite(wingbeat_phase_rad) ||
        !std::isfinite(wingbeat_amount) ||
        !std::isfinite(ground_forward_speed_mps))
    {
        return make_error("Flight animation received an invalid pose, time, or ground speed value.");
    }
    if (bind_pose.local_matrices.size() != mesh.rig_nodes.size() ||
        bind_pose.world_matrices.size() != mesh.rig_nodes.size())
    {
        return make_error("Flight animation bind pose does not match the model rig.");
    }

    const double safe_delta = std::min(delta_time_s, kMaximumDeltaSeconds);
    const double safe_wingbeat = std::clamp(wingbeat_amount, 0.0, 1.0);
    const double ground_walk_rate = role == GltfFlightAnimationRole::ground_walk
        ? std::clamp(
              ground_forward_speed_mps / kGroundWalkReferenceSpeedMps,
              -kMaximumGroundWalkPlaybackRate,
              kMaximumGroundWalkPlaybackRate)
        : 1.0;

    if (!initialized_)
    {
        active_role_ = role;
        transition_from_pose_ = bind_pose;
        current_pose_ = bind_pose;
        transition_elapsed_s_ = 0.0;
        clip_elapsed_s_ = 0.0;
        initialized_ = true;
    }
    else if (role != active_role_)
    {
        active_role_ = role;
        transition_from_pose_ = current_pose_;
        transition_elapsed_s_ = 0.0;
        clip_elapsed_s_ = 0.0;
        one_shot_finished_ = false;
    }

    const bool one_shot =
        role == GltfFlightAnimationRole::takeoff ||
        role == GltfFlightAnimationRole::landing;
    if (!one_shot)
    {
        one_shot_finished_ = false;
    }

    GltfAnimationPoseResult target_pose = bind_pose;
    const std::size_t clip_index = clips_.for_role(role);
    const double clip_duration = clip_index < mesh.animations.size()
        ? static_cast<double>(mesh.animations[clip_index].duration_seconds)
        : 0.0;
    const bool has_clip =
        std::isfinite(clip_duration) && clip_duration > 0.0;
    if (one_shot && !has_clip)
    {
        one_shot_finished_ = true;
    }

    if (has_clip)
    {
        float clip_time = 0.0F;
        if (role == GltfFlightAnimationRole::flap)
        {
            double phase = std::fmod(wingbeat_phase_rad, kTwoPi);
            if (phase < 0.0)
            {
                phase += kTwoPi;
            }
            clip_time = static_cast<float>(
                phase / kTwoPi *
                static_cast<double>(mesh.animations[clip_index].duration_seconds));
        }
        else
        {
            if (one_shot)
            {
                clip_elapsed_s_ = std::min(
                    clip_elapsed_s_ + safe_delta,
                    clip_duration);
                one_shot_finished_ = clip_elapsed_s_ >= clip_duration;
            }
            else
            {
                clip_elapsed_s_ = std::fmod(
                    clip_elapsed_s_ + safe_delta * ground_walk_rate,
                    clip_duration);
                if (clip_elapsed_s_ < 0.0)
                {
                    clip_elapsed_s_ += clip_duration;
                }
            }
            clip_time = static_cast<float>(clip_elapsed_s_);
        }

        const bool loop_clip =
            role != GltfFlightAnimationRole::flap &&
            role != GltfFlightAnimationRole::takeoff &&
            role != GltfFlightAnimationRole::landing;
        target_pose = sample_gltf_animation(
            mesh, clip_index, clip_time, loop_clip);
        if (!target_pose.success)
        {
            return target_pose;
        }
    }

    if (role == GltfFlightAnimationRole::flap && has_clip)
    {
        target_pose = blend_gltf_animation_poses(
            mesh,
            bind_pose,
            target_pose,
            static_cast<float>(safe_wingbeat));
        if (!target_pose.success)
        {
            return target_pose;
        }
    }

    transition_elapsed_s_ = std::min(
        transition_elapsed_s_ + safe_delta,
        kTransitionDurationSeconds);
    const float transition_alpha = static_cast<float>(
        transition_elapsed_s_ / kTransitionDurationSeconds);

    GltfAnimationPoseResult output = transition_alpha >= 1.0F
        ? std::move(target_pose)
        : blend_gltf_animation_poses(
              mesh,
              transition_from_pose_,
              target_pose,
              transition_alpha);
    if (!output.success)
    {
        return output;
    }

    current_pose_ = output;
    return output;
}

bool GltfFlightAnimator::one_shot_finished() const noexcept
{
    return one_shot_finished_;
}

void GltfFlightAnimator::reset() noexcept
{
    active_role_ = GltfFlightAnimationRole::idle;
    transition_from_pose_ = {};
    current_pose_ = {};
    transition_elapsed_s_ = 0.0;
    clip_elapsed_s_ = 0.0;
    one_shot_finished_ = false;
    initialized_ = false;
}
} // namespace bg3::assets

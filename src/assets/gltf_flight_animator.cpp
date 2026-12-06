#include "assets/gltf_flight_animator.hpp"
#include "animation/leg_ik.hpp"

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

using Matrix4 = std::array<float, 16>;
using Quaternion = std::array<float, 4>;

Quaternion multiply_quaternions(
    const Quaternion& a,
    const Quaternion& b) noexcept
{
    return {
        a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
        a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
        a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
        a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]
    };
}

Matrix4 compose_leg_trs(
    const std::array<float, 3>& t,
    const Quaternion& input_rotation,
    const std::array<float, 3>& s) noexcept
{
    Quaternion q = input_rotation;
    const float length_squared =
        q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (!std::isfinite(length_squared) || length_squared <= 1.0e-12F)
    {
        return {};
    }
    const float inverse_length = 1.0F / std::sqrt(length_squared);
    for (float& component : q) component *= inverse_length;
    const float x=q[0], y=q[1], z=q[2], w=q[3];
    const float xx=x*x, yy=y*y, zz=z*z, xy=x*y, xz=x*z, yz=y*z;
    const float wx=w*x, wy=w*y, wz=w*z;
    return {
        (1.0F-2.0F*(yy+zz))*s[0], (2.0F*(xy+wz))*s[0],
        (2.0F*(xz-wy))*s[0], 0.0F,
        (2.0F*(xy-wz))*s[1], (1.0F-2.0F*(xx+zz))*s[1],
        (2.0F*(yz+wx))*s[1], 0.0F,
        (2.0F*(xz+wy))*s[2], (2.0F*(yz-wx))*s[2],
        (1.0F-2.0F*(xx+yy))*s[2], 0.0F,
        t[0],t[1],t[2],1.0F
    };
}

Matrix4 multiply_matrices(const Matrix4& a, const Matrix4& b) noexcept
{
    Matrix4 out{};
    for (std::size_t column=0;column<4;++column)
        for (std::size_t row=0;row<4;++row)
            for (std::size_t k=0;k<4;++k)
                out[column*4+row]+=a[k*4+row]*b[column*4+k];
    return out;
}

bool apply_ground_leg_ik(
    const GltfMeshData& mesh,
    GltfAnimationPoseResult& pose,
    double phase,
    double speed_mps)
{
    constexpr std::array<const char*, 6> names{
        "left_leg_joint", "left_knee_joint", "left_ankle_joint",
        "right_leg_joint", "right_knee_joint", "right_ankle_joint"
    };
    std::array<std::size_t, 6> nodes{};
    nodes.fill(mesh.rig_nodes.size());
    for (std::size_t i=0;i<mesh.rig_nodes.size();++i)
        for (std::size_t n=0;n<names.size();++n)
            if (mesh.rig_nodes[i].name==names[n]) nodes[n]=i;

    // Generic user-supplied ground-walk clips need not use the bundled
    // pigeon's joint names. Leave those rigs on their authored animation.
    if (std::any_of(nodes.begin(),nodes.end(),
        [&mesh](std::size_t n){return n>=mesh.rig_nodes.size();}))
        return true;
    if (pose.local_rotations.size()!=mesh.rig_nodes.size() ||
        pose.local_translations.size()!=mesh.rig_nodes.size() ||
        pose.local_scales.size()!=mesh.rig_nodes.size() ||
        pose.local_matrices.size()!=mesh.rig_nodes.size())
        return false;

    const double stride = std::clamp(std::abs(speed_mps),0.0,3.0);
    const double stride_length = 0.035 * stride / 3.0 + 0.010;
    const double leg_phase[2]{phase,phase+3.14159265358979323846};
    for (std::size_t leg=0;leg<2;++leg)
    {
        const double swing=std::sin(leg_phase[leg]);
        const double lift=0.022*std::max(0.0,swing);
        const bg3::animation::LegIkTarget target{
            stride_length*swing,
            -0.18+lift,
            0.0
        };
        const auto solved=bg3::animation::solve_two_bone_leg_ik(
            target,0.10,0.10,1);
        if (!solved.success) return false;

        const std::size_t base=leg*3;
        const double angles[3]{
            solved.hip_pitch_rad+1.57079632679489661923,
            solved.knee_flexion_rad,
            solved.ankle_pitch_rad
        };
        for (std::size_t joint=0;joint<3;++joint)
        {
            const std::size_t node=nodes[base+joint];
            const float half=static_cast<float>(angles[joint]*0.5);
            const Quaternion delta{0.0F,std::sin(half),0.0F,std::cos(half)};
            // IK owns these three joints while walking; do not stack its
            // solution on top of the legacy hip-swing animation channels.
            pose.local_rotations[node]=multiply_quaternions(
                mesh.rig_nodes[node].rotation,delta);
        }
    }

    for (std::size_t i=0;i<mesh.rig_nodes.size();++i)
    {
        if (i>=pose.local_trs_enabled.size() || pose.local_trs_enabled[i]==0U)
            continue;
        pose.local_matrices[i]=compose_leg_trs(
            pose.local_translations[i],pose.local_rotations[i],pose.local_scales[i]);
        for(float value:pose.local_matrices[i])
            if(!std::isfinite(value)) return false;
    }

    pose.world_matrices.resize(mesh.rig_nodes.size());
    std::vector<std::uint8_t> visited(mesh.rig_nodes.size(),0U);
    std::vector<std::uint32_t> pending;
    pending.reserve(mesh.rig_nodes.size());
    for(std::size_t i=0;i<mesh.rig_nodes.size();++i)
        if(mesh.rig_nodes[i].parent_index==kNoGltfNode)
        {pending.push_back(static_cast<std::uint32_t>(i));visited[i]=1U;}
    for(std::size_t cursor=0;cursor<pending.size();++cursor)
    {
        const std::uint32_t node=pending[cursor];
        const std::uint32_t parent=mesh.rig_nodes[node].parent_index;
        pose.world_matrices[node]=parent==kNoGltfNode
            ? pose.local_matrices[node]
            : multiply_matrices(pose.world_matrices[parent],pose.local_matrices[node]);
        for(std::size_t child=0;child<mesh.rig_nodes.size();++child)
            if(mesh.rig_nodes[child].parent_index==node)
            {
                if(visited[child]!=0U)return false;
                visited[child]=1U;
                pending.push_back(static_cast<std::uint32_t>(child));
            }
    }
    return pending.size()==mesh.rig_nodes.size();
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

    if (role == GltfFlightAnimationRole::ground_walk)
    {
        const double walk_phase = has_clip
            ? (clip_elapsed_s_ / clip_duration) * kTwoPi
            : 0.0;
        if (!apply_ground_leg_ik(
                mesh, output, walk_phase, ground_forward_speed_mps))
        {
            return make_error("Could not apply procedural ground-leg IK to the imported pigeon rig.");
        }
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

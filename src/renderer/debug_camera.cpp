#include "renderer/debug_camera.hpp"

#include <algorithm>
#include <cstddef>
#include <cmath>

namespace bg3::renderer
{
namespace
{
constexpr float kPi = 3.14159265358979323846F;
constexpr float kNearPlane = 0.1F;
constexpr float kFarPlane = 500.0F;
constexpr float kVerticalFieldOfView = 65.0F * kPi / 180.0F;

float dot(const Vec3f& a, const Vec3f& b) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3f multiply(const Vec3f& value, float scalar) noexcept
{
    return {value.x * scalar, value.y * scalar, value.z * scalar};
}

Vec3f cross(const Vec3f& a, const Vec3f& b) noexcept
{
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

Vec3f normalized(const Vec3f& value) noexcept
{
    const float magnitude_squared = dot(value, value);
    if (!std::isfinite(magnitude_squared) || magnitude_squared <= 1.0e-12F)
    {
        return {};
    }

    return multiply(value, 1.0F / std::sqrt(magnitude_squared));
}

std::array<float, 16> multiply_matrices(
    const std::array<float, 16>& a,
    const std::array<float, 16>& b) noexcept
{
    std::array<float, 16> result{};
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

void DebugCamera::rotate(float yaw_delta_rad, float pitch_delta_rad) noexcept
{
    if (!std::isfinite(yaw_delta_rad) || !std::isfinite(pitch_delta_rad))
    {
        return;
    }

    yaw_rad_ = std::remainder(yaw_rad_ + yaw_delta_rad, 2.0F * kPi);
    pitch_rad_ = std::clamp(
        pitch_rad_ + pitch_delta_rad,
        -1.52F,
        1.52F);
}

void DebugCamera::move(const CameraMovement& movement, float delta_time_s) noexcept
{
    if (!std::isfinite(delta_time_s) || delta_time_s <= 0.0F ||
        !std::isfinite(movement.forward) || !std::isfinite(movement.right) ||
        !std::isfinite(movement.up))
    {
        return;
    }

    const float delta = std::clamp(delta_time_s, 0.0F, 0.1F);
    const float cosine = std::cos(yaw_rad_);
    const float sine = std::sin(yaw_rad_);

    const Vec3f forward{cosine, sine, 0.0F};
    const Vec3f right{-sine, cosine, 0.0F};
    Vec3f direction{
        forward.x * movement.forward + right.x * movement.right,
        forward.y * movement.forward + right.y * movement.right,
        movement.up
    };

    const float magnitude_squared = dot(direction, direction);
    if (magnitude_squared <= 1.0e-12F)
    {
        return;
    }

    direction = normalized(direction);
    const float speed = movement_speed_mps_ * (movement.boost ? 4.0F : 1.0F);
    const Vec3f offset = multiply(direction, speed * delta);
    position_.x += offset.x;
    position_.y += offset.y;
    position_.z += offset.z;
}

void DebugCamera::translate(const Vec3f& offset) noexcept
{
    if (!std::isfinite(offset.x) || !std::isfinite(offset.y) ||
        !std::isfinite(offset.z))
    {
        return;
    }

    position_.x += offset.x;
    position_.y += offset.y;
    position_.z += offset.z;
}

std::array<float, 16> DebugCamera::view_projection(float aspect_ratio) const noexcept
{
    const float safe_aspect = std::isfinite(aspect_ratio) && aspect_ratio > 1.0e-5F
        ? aspect_ratio : 1.0F;

    const float cosine_pitch = std::cos(pitch_rad_);
    const float sine_pitch = std::sin(pitch_rad_);
    const float cosine_yaw = std::cos(yaw_rad_);
    const float sine_yaw = std::sin(yaw_rad_);

    const Vec3f forward{
        cosine_pitch * cosine_yaw,
        cosine_pitch * sine_yaw,
        sine_pitch
    };
    const Vec3f world_up{0.0F, 0.0F, 1.0F};
    const Vec3f side = normalized(cross(forward, world_up));
    const Vec3f up = cross(side, forward);

    std::array<float, 16> view{};
    view[0] = side.x;
    view[4] = side.y;
    view[8] = side.z;
    view[12] = -dot(side, position_);
    view[1] = up.x;
    view[5] = up.y;
    view[9] = up.z;
    view[13] = -dot(up, position_);
    view[2] = -forward.x;
    view[6] = -forward.y;
    view[10] = -forward.z;
    view[14] = dot(forward, position_);
    view[15] = 1.0F;

    const float focal_length = 1.0F / std::tan(kVerticalFieldOfView * 0.5F);
    std::array<float, 16> projection{};
    projection[0] = focal_length / safe_aspect;
    projection[5] = -focal_length; // Vulkan framebuffer Y points down.
    projection[10] = kFarPlane / (kNearPlane - kFarPlane);
    projection[11] = -1.0F;
    projection[14] = (kFarPlane * kNearPlane) / (kNearPlane - kFarPlane);

    return multiply_matrices(projection, view);
}

const Vec3f& DebugCamera::position() const noexcept
{
    return position_;
}

float DebugCamera::yaw_rad() const noexcept
{
    return yaw_rad_;
}

float DebugCamera::pitch_rad() const noexcept
{
    return pitch_rad_;
}
} // namespace bg3::renderer

#pragma once

#include <array>

namespace bg3::renderer
{
struct Vec3f
{
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
};

struct CameraMovement
{
    float forward = 0.0F;
    float right = 0.0F;
    float up = 0.0F;
    bool boost = false;
};

class DebugCamera
{
public:
    DebugCamera() noexcept = default;

    void rotate(float yaw_delta_rad, float pitch_delta_rad) noexcept;
    void move(const CameraMovement& movement, float delta_time_s) noexcept;
    void translate(const Vec3f& offset) noexcept;

    [[nodiscard]] std::array<float, 16> view_projection(float aspect_ratio) const noexcept;
    [[nodiscard]] const Vec3f& position() const noexcept;
    [[nodiscard]] float yaw_rad() const noexcept;
    [[nodiscard]] float pitch_rad() const noexcept;

private:
    Vec3f position_{8.0F, -12.0F, 7.0F};
    float yaw_rad_ = 2.15879893F;
    float pitch_rad_ = -0.39479112F;
    float movement_speed_mps_ = 9.0F;
};
} // namespace bg3::renderer

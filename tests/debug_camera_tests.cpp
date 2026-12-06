#include "renderer/debug_camera.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <string_view>

namespace
{
using namespace bg3::renderer;

int fail(std::string_view message)
{
    std::cerr << "FAIL: " << message << '\n';
    return 1;
}

bool nearly_equal(float a, float b, float tolerance = 1.0e-4F)
{
    return std::abs(a - b) <= tolerance;
}

Vec3f forward_from_angles(float yaw, float pitch)
{
    const float cosine_pitch = std::cos(pitch);
    return {
        cosine_pitch * std::cos(yaw),
        cosine_pitch * std::sin(yaw),
        std::sin(pitch)
    };
}

int test_view_projection_centers_forward_point()
{
    DebugCamera camera;
    const Vec3f position = camera.position();
    const Vec3f forward = forward_from_angles(camera.yaw_rad(), camera.pitch_rad());
    const Vec3f target{
        position.x + forward.x * 10.0F,
        position.y + forward.y * 10.0F,
        position.z + forward.z * 10.0F
    };

    const auto matrix = camera.view_projection(16.0F / 9.0F);
    const float clip_x = matrix[0] * target.x + matrix[4] * target.y +
                         matrix[8] * target.z + matrix[12];
    const float clip_y = matrix[1] * target.x + matrix[5] * target.y +
                         matrix[9] * target.z + matrix[13];
    const float clip_z = matrix[2] * target.x + matrix[6] * target.y +
                         matrix[10] * target.z + matrix[14];
    const float clip_w = matrix[3] * target.x + matrix[7] * target.y +
                         matrix[11] * target.z + matrix[15];

    if (!(clip_w > 0.0F))
        return fail("camera test: point in front has non-positive clip W");
    if (!nearly_equal(clip_x / clip_w, 0.0F) ||
        !nearly_equal(clip_y / clip_w, 0.0F))
        return fail("camera test: forward point is not centered");
    const float depth = clip_z / clip_w;
    if (!(depth > 0.0F && depth < 1.0F))
        return fail("camera test: depth is outside Vulkan zero-to-one clip range");
    return 0;
}

int test_camera_movement_is_bounded()
{
    DebugCamera camera;
    const Vec3f initial = camera.position();
    camera.move(CameraMovement{.forward = 1.0F}, 1.0F);
    const Vec3f moved = camera.position();

    const float distance = std::sqrt(
        (moved.x - initial.x) * (moved.x - initial.x) +
        (moved.y - initial.y) * (moved.y - initial.y) +
        (moved.z - initial.z) * (moved.z - initial.z));

    if (!nearly_equal(distance, 0.9F))
        return fail("camera test: long frame was not clamped to 0.1 seconds");
    return 0;
}

int test_diagonal_movement_is_normalized()
{
    DebugCamera forward_camera;
    DebugCamera diagonal_camera;

    const Vec3f forward_initial = forward_camera.position();
    const Vec3f diagonal_initial = diagonal_camera.position();

    forward_camera.move(CameraMovement{.forward = 1.0F}, 1.0F / 60.0F);
    diagonal_camera.move(
        CameraMovement{.forward = 1.0F, .right = 1.0F}, 1.0F / 60.0F);

    const Vec3f a = forward_camera.position();
    const Vec3f b = diagonal_camera.position();
    const float forward_distance = std::sqrt(
        (a.x - forward_initial.x) * (a.x - forward_initial.x) +
        (a.y - forward_initial.y) * (a.y - forward_initial.y) +
        (a.z - forward_initial.z) * (a.z - forward_initial.z));
    const float diagonal_distance = std::sqrt(
        (b.x - diagonal_initial.x) * (b.x - diagonal_initial.x) +
        (b.y - diagonal_initial.y) * (b.y - diagonal_initial.y) +
        (b.z - diagonal_initial.z) * (b.z - diagonal_initial.z));

    if (!nearly_equal(forward_distance, diagonal_distance))
        return fail("camera test: diagonal movement is faster than straight movement");
    return 0;
}

int test_rotation_clamps_pitch_and_rejects_non_finite_values()
{
    DebugCamera camera;
    camera.rotate(0.25F, 100.0F);
    if (!(camera.pitch_rad() <= 1.52F && camera.pitch_rad() >= -1.52F))
        return fail("camera test: pitch was not clamped");

    const float yaw_before = camera.yaw_rad();
    camera.rotate(std::numeric_limits<float>::quiet_NaN(), 0.0F);
    if (!nearly_equal(camera.yaw_rad(), yaw_before))
        return fail("camera test: non-finite rotation changed camera state");

    const Vec3f before = camera.position();
    camera.move(CameraMovement{.forward = 1.0F},
                std::numeric_limits<float>::quiet_NaN());
    if (!nearly_equal(camera.position().x, before.x) ||
        !nearly_equal(camera.position().y, before.y) ||
        !nearly_equal(camera.position().z, before.z))
        return fail("camera test: non-finite timestep changed camera position");
    return 0;
}

} // namespace

int main()
{
    if (test_view_projection_centers_forward_point() != 0 ||
        test_camera_movement_is_bounded() != 0 ||
        test_diagonal_movement_is_normalized() != 0 ||
        test_rotation_clamps_pitch_and_rejects_non_finite_values() != 0)
    {
        return 1;
    }

    std::cout << "All Bird Game 3 camera tests passed.\n";
    return 0;
}

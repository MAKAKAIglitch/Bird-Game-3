#include "simulation/flight_sandbox.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace bg3::simulation
{
namespace
{
FlightState make_initial_state() noexcept
{
    FlightState state{};
    state.position_m = {0.0, 0.0, 3.0};
    state.velocity_mps = {12.0, 0.0, 0.0};
    state.orientation.pitch_rad = 0.15;
    return state;
}

double interpolate_angle(double from, double to, double alpha) noexcept
{
    return from + std::remainder(to - from, 2.0 * std::numbers::pi) * alpha;
}

double interpolate_value(double from, double to, double alpha) noexcept
{
    return from + (to - from) * alpha;
}

Vec3 interpolate_vector(const Vec3& from, const Vec3& to, double alpha) noexcept
{
    return {
        interpolate_value(from.x, to.x, alpha),
        interpolate_value(from.y, to.y, alpha),
        interpolate_value(from.z, to.z, alpha)
    };
}
} // namespace

FlightSandbox::FlightSandbox() noexcept
{
    reset();
}

bool FlightSandbox::set_controls(const FlightControl& controls) noexcept
{
    if (!std::isfinite(controls.wingbeat) ||
        !std::isfinite(controls.pitch) ||
        !std::isfinite(controls.roll) ||
        !std::isfinite(controls.yaw))
    {
        return false;
    }

    controls_.wingbeat = std::clamp(controls.wingbeat, 0.0, 1.0);
    controls_.pitch = std::clamp(controls.pitch, -1.0, 1.0);
    controls_.roll = std::clamp(controls.roll, -1.0, 1.0);
    controls_.yaw = std::clamp(controls.yaw, -1.0, 1.0);
    return true;
}

FixedStepResult FlightSandbox::advance(double frame_delta_s) noexcept
{
    return clock_.advance(frame_delta_s, &FlightSandbox::step_callback, this);
}

void FlightSandbox::reset() noexcept
{
    clock_.reset();
    previous_state_ = make_initial_state();
    current_state_ = previous_state_;
    controls_ = {};
    telemetry_ = {};
}

FlightState FlightSandbox::interpolated_state() const noexcept
{
    const double alpha = clock_.interpolation_alpha();
    FlightState result = current_state_;
    result.position_m = interpolate_vector(
        previous_state_.position_m, current_state_.position_m, alpha);
    result.velocity_mps = interpolate_vector(
        previous_state_.velocity_mps, current_state_.velocity_mps, alpha);
    result.angular_velocity_rad_s = interpolate_vector(
        previous_state_.angular_velocity_rad_s,
        current_state_.angular_velocity_rad_s,
        alpha);
    result.orientation.pitch_rad = interpolate_angle(
        previous_state_.orientation.pitch_rad,
        current_state_.orientation.pitch_rad,
        alpha);
    result.orientation.roll_rad = interpolate_angle(
        previous_state_.orientation.roll_rad,
        current_state_.orientation.roll_rad,
        alpha);
    result.orientation.yaw_rad = interpolate_angle(
        previous_state_.orientation.yaw_rad,
        current_state_.orientation.yaw_rad,
        alpha);
    return result;
}

const FlightState& FlightSandbox::state() const noexcept
{
    return current_state_;
}

const FlightControl& FlightSandbox::controls() const noexcept
{
    return controls_;
}

const AeroTelemetry& FlightSandbox::telemetry() const noexcept
{
    return telemetry_;
}

bool FlightSandbox::step_callback(void* user_data, double fixed_delta_time_s) noexcept
{
    if (user_data == nullptr)
    {
        return false;
    }

    return static_cast<FlightSandbox*>(user_data)->step(fixed_delta_time_s);
}

bool FlightSandbox::step(double fixed_delta_time_s) noexcept
{
    previous_state_ = current_state_;
    return step_flight(
        current_state_,
        environment_,
        parameters_,
        controls_,
        fixed_delta_time_s,
        &telemetry_);
}
} // namespace bg3::simulation

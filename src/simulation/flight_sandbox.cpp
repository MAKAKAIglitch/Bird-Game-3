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
    state.position_m = {0.0, 0.0, 0.0};
    state.velocity_mps = {};
    state.orientation.pitch_rad = 0.0;
    state.grounded = true;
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
    environment_.ground_plane_enabled = true;
    reset();
}

bool FlightSandbox::set_controls(const FlightControl& controls) noexcept
{
    if (!std::isfinite(controls.wingbeat) ||
        !std::isfinite(controls.pitch) ||
        !std::isfinite(controls.roll) ||
        !std::isfinite(controls.yaw) ||
        !std::isfinite(controls.ground_throttle) ||
        !std::isfinite(controls.ground_steer) ||
        !std::isfinite(controls.ground_pitch))
    {
        return false;
    }

    controls_.wingbeat = std::clamp(controls.wingbeat, 0.0, 1.0);
    controls_.pitch = std::clamp(controls.pitch, -1.0, 1.0);
    controls_.roll = std::clamp(controls.roll, -1.0, 1.0);
    controls_.yaw = std::clamp(controls.yaw, -1.0, 1.0);
    controls_.ground_throttle = std::clamp(controls.ground_throttle, -1.0, 1.0);
    controls_.ground_steer = std::clamp(controls.ground_steer, -1.0, 1.0);
    controls_.ground_pitch = std::clamp(controls.ground_pitch, -1.0, 1.0);
    return true;
}

FixedStepResult FlightSandbox::advance(double frame_delta_s) noexcept
{
    contact_event_ = FlightContactEvent::none;
    return clock_.advance(frame_delta_s, &FlightSandbox::step_callback, this);
}

void FlightSandbox::reset() noexcept
{
    clock_.reset();
    previous_state_ = make_initial_state();
    previous_state_.position_m.z =
        environment_.ground_height_m + parameters_.ground_clearance_m;
    current_state_ = previous_state_;
    controls_ = {};
    contact_event_ = FlightContactEvent::none;
    telemetry_ = {};
    wingbeat_phase_rad_ = 0.0;
    previous_wingbeat_amount_ = 0.0;
    wingbeat_amount_ = 0.0;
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

FlightContactEvent FlightSandbox::contact_event() const noexcept
{
    return contact_event_;
}

double FlightSandbox::wingbeat_phase_rad() const noexcept
{
    return wingbeat_phase_rad_;
}

double FlightSandbox::interpolated_wingbeat_phase_rad() const noexcept
{
    if (controls_.wingbeat <= 0.0)
    {
        return wingbeat_phase_rad_;
    }

    constexpr double kWingbeatFrequencyHz = 6.0;
    constexpr double kTwoPi = 6.28318530717958647692;
    const double render_remainder =
        clock_.accumulated_time_s() * kTwoPi * kWingbeatFrequencyHz;
    return std::remainder(wingbeat_phase_rad_ + render_remainder, kTwoPi);
}

double FlightSandbox::interpolated_wingbeat_amount() const noexcept
{
    const double alpha = clock_.interpolation_alpha();
    return previous_wingbeat_amount_ +
           (wingbeat_amount_ - previous_wingbeat_amount_) * alpha;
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
    FlightState next_state = current_state_;
    AeroTelemetry next_telemetry = telemetry_;
    if (!step_flight(
            next_state,
            environment_,
            parameters_,
            controls_,
            fixed_delta_time_s,
            &next_telemetry))
    {
        return false;
    }

    if (contact_event_ == FlightContactEvent::none)
    {
        if (current_state_.grounded && !next_state.grounded)
        {
            contact_event_ = FlightContactEvent::takeoff;
        }
        else if (!current_state_.grounded && next_state.grounded)
        {
            contact_event_ = FlightContactEvent::landing;
        }
    }

    previous_state_ = current_state_;
    current_state_ = next_state;
    telemetry_ = next_telemetry;

    previous_wingbeat_amount_ = wingbeat_amount_;
    constexpr double kVisualWingbeatBlendRate = 8.0;
    const double blend_delta = std::clamp(
        controls_.wingbeat - wingbeat_amount_,
        -kVisualWingbeatBlendRate * fixed_delta_time_s,
        kVisualWingbeatBlendRate * fixed_delta_time_s);
    wingbeat_amount_ += blend_delta;

    if (controls_.wingbeat > 0.0)
    {
        constexpr double kWingbeatFrequencyHz = 6.0;
        constexpr double kTwoPi = 6.28318530717958647692;
        wingbeat_phase_rad_ = std::remainder(
            wingbeat_phase_rad_ + kTwoPi * kWingbeatFrequencyHz * fixed_delta_time_s,
            kTwoPi);
    }
    return true;
}
} // namespace bg3::simulation

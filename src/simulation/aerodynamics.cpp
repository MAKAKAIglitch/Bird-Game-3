#include "simulation/aerodynamics.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace bg3::simulation
{
namespace
{
constexpr double kEpsilon = 1.0e-9;
constexpr double kMaximumPitchRad = 1.5533430342749532; // 89 degrees

Vec3 add(const Vec3& a, const Vec3& b) noexcept
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec3 subtract(const Vec3& a, const Vec3& b) noexcept
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 multiply(const Vec3& value, double scalar) noexcept
{
    return {value.x * scalar, value.y * scalar, value.z * scalar};
}

double dot(const Vec3& a, const Vec3& b) noexcept
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

double length(const Vec3& value) noexcept
{
    return std::sqrt(dot(value, value));
}

Vec3 normalized(const Vec3& value) noexcept
{
    const double magnitude = length(value);
    if (magnitude <= kEpsilon)
    {
        return {};
    }
    return multiply(value, 1.0 / magnitude);
}

bool finite(const Vec3& value) noexcept
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool finite(const FlightState& state) noexcept
{
    return finite(state.position_m) && finite(state.velocity_mps) &&
           finite(state.angular_velocity_rad_s) &&
           std::isfinite(state.orientation.pitch_rad) &&
           std::isfinite(state.orientation.roll_rad) &&
           std::isfinite(state.orientation.yaw_rad);
}

bool valid_parameters(const FlightParameters& p) noexcept
{
    return std::isfinite(p.mass_kg) && p.mass_kg > 0.0 &&
           std::isfinite(p.wing_area_m2) && p.wing_area_m2 > 0.0 &&
           std::isfinite(p.frontal_area_m2) && p.frontal_area_m2 >= 0.0 &&
           std::isfinite(p.aspect_ratio) && p.aspect_ratio > 0.0 &&
           std::isfinite(p.oswald_efficiency) && p.oswald_efficiency > 0.0 &&
           std::isfinite(p.lift_slope_per_rad) && p.lift_slope_per_rad > 0.0 &&
           std::isfinite(p.max_lift_coefficient) && p.max_lift_coefficient > 0.0 &&
           std::isfinite(p.stall_angle_rad) && p.stall_angle_rad > 0.0 &&
           p.stall_angle_rad < std::numbers::pi / 2.0 &&
           std::isfinite(p.profile_drag_coefficient) && p.profile_drag_coefficient >= 0.0 &&
           std::isfinite(p.parasite_drag_coefficient) && p.parasite_drag_coefficient >= 0.0 &&
           std::isfinite(p.max_wing_thrust_n) && p.max_wing_thrust_n >= 0.0 &&
           finite(p.moment_of_inertia_kg_m2) &&
           p.moment_of_inertia_kg_m2.x > 0.0 &&
           p.moment_of_inertia_kg_m2.y > 0.0 &&
           p.moment_of_inertia_kg_m2.z > 0.0 &&
           finite(p.control_torque_nm) &&
           std::isfinite(p.angular_damping_nm_per_rad_s) &&
           p.angular_damping_nm_per_rad_s >= 0.0 &&
           std::isfinite(p.ground_clearance_m) && p.ground_clearance_m > 0.0 &&
           std::isfinite(p.minimum_takeoff_speed_mps) &&
           p.minimum_takeoff_speed_mps >= 0.0 &&
           std::isfinite(p.minimum_takeoff_wingbeat) &&
           p.minimum_takeoff_wingbeat >= 0.0 &&
           p.minimum_takeoff_wingbeat <= 1.0 &&
           std::isfinite(p.ground_roll_resistance_mps2) &&
           p.ground_roll_resistance_mps2 >= 0.0 &&
           std::isfinite(p.ground_acceleration_mps2) &&
           p.ground_acceleration_mps2 >= 0.0 &&
           std::isfinite(p.ground_braking_mps2) &&
           p.ground_braking_mps2 >= 0.0 &&
           std::isfinite(p.ground_turn_rate_rad_s) &&
           p.ground_turn_rate_rad_s >= 0.0 &&
           std::isfinite(p.ground_pitch_rate_rad_s) &&
           p.ground_pitch_rate_rad_s > 0.0 &&
           std::isfinite(p.maximum_ground_pitch_rad) &&
           p.maximum_ground_pitch_rad > 0.0 &&
           p.maximum_ground_pitch_rad < kMaximumPitchRad &&
           std::isfinite(p.ground_lateral_friction_per_s) &&
           p.ground_lateral_friction_per_s >= 0.0;
}

void make_body_basis(const EulerAngles& angles, Vec3& forward, Vec3& right, Vec3& up) noexcept
{
    const double cp = std::cos(angles.pitch_rad);
    const double sp = std::sin(angles.pitch_rad);
    const double cy = std::cos(angles.yaw_rad);
    const double sy = std::sin(angles.yaw_rad);
    const double cr = std::cos(angles.roll_rad);
    const double sr = std::sin(angles.roll_rad);

    forward = {cp * cy, cp * sy, sp};
    const Vec3 unrolled_right{-sy, cy, 0.0};
    const Vec3 unrolled_up{-sp * cy, -sp * sy, cp};
    right = add(multiply(unrolled_right, cr), multiply(unrolled_up, -sr));
    up = add(multiply(unrolled_up, cr), multiply(unrolled_right, sr));
}

double calculate_lift_coefficient(double angle_of_attack, const FlightParameters& p) noexcept
{
    const double magnitude = std::abs(angle_of_attack);
    const double sign = std::signbit(angle_of_attack) ? -1.0 : 1.0;
    const double linear = std::min(p.lift_slope_per_rad * magnitude, p.max_lift_coefficient);

    if (magnitude <= p.stall_angle_rad)
    {
        return sign * linear;
    }

    // Simple post-stall falloff; this is not a dynamic-stall simulation.
    const double remaining = std::max(0.0,
        1.0 - (magnitude - p.stall_angle_rad) /
                  (std::numbers::pi / 2.0 - p.stall_angle_rad));
    return sign * p.max_lift_coefficient * remaining;
}

double clamp_control(double value, double minimum, double maximum) noexcept
{
    return std::clamp(value, minimum, maximum);
}

double wrap_angle(double angle) noexcept
{
    return std::remainder(angle, 2.0 * std::numbers::pi);
}
} // namespace

bool evaluate_flight_forces(
    const FlightState& state,
    const FlightEnvironment& environment,
    const FlightParameters& parameters,
    const FlightControl& control,
    AeroTelemetry& telemetry) noexcept
{
    telemetry = {};
    if (!finite(state) || !valid_parameters(parameters) ||
        !finite(environment.wind_velocity_mps) || !finite(environment.gravity_mps2) ||
        (environment.ground_plane_enabled && !std::isfinite(environment.ground_height_m)) ||
        !std::isfinite(environment.air_density_kg_m3) || environment.air_density_kg_m3 <= 0.0 ||
        !std::isfinite(control.wingbeat) || !std::isfinite(control.pitch) ||
        !std::isfinite(control.roll) || !std::isfinite(control.yaw) ||
        !std::isfinite(control.ground_throttle) ||
        !std::isfinite(control.ground_steer) ||
        !std::isfinite(control.ground_pitch))
    {
        return false;
    }

    Vec3 forward{};
    Vec3 right{};
    Vec3 up{};
    make_body_basis(state.orientation, forward, right, up);

    const Vec3 air_velocity = subtract(state.velocity_mps, environment.wind_velocity_mps);
    const double airspeed = length(air_velocity);
    telemetry.airspeed_mps = airspeed;
    telemetry.dynamic_pressure_pa = 0.5 * environment.air_density_kg_m3 * airspeed * airspeed;
    telemetry.weight_force_n = multiply(environment.gravity_mps2, parameters.mass_kg);

    const double wingbeat = clamp_control(control.wingbeat, 0.0, 1.0);
    telemetry.thrust_force_n = multiply(forward, parameters.max_wing_thrust_n * wingbeat);

    if (airspeed > kEpsilon)
    {
        const Vec3 flow_direction = multiply(air_velocity, 1.0 / airspeed);
        const double forward_speed = dot(air_velocity, forward);
        const double normal_speed = -dot(air_velocity, up);
        telemetry.angle_of_attack_rad = std::atan2(normal_speed, forward_speed);
        telemetry.lift_coefficient = calculate_lift_coefficient(
            telemetry.angle_of_attack_rad, parameters);
        telemetry.stalled = std::abs(telemetry.angle_of_attack_rad) > parameters.stall_angle_rad;

        Vec3 lift_direction = subtract(up, multiply(flow_direction, dot(up, flow_direction)));
        if (length(lift_direction) <= kEpsilon)
        {
            const Vec3 world_up{0.0, 0.0, 1.0};
            lift_direction = subtract(world_up, multiply(flow_direction, dot(world_up, flow_direction)));
        }
        lift_direction = normalized(lift_direction);

        const double q = telemetry.dynamic_pressure_pa;
        const double lift_magnitude = q * parameters.wing_area_m2 *
                                      telemetry.lift_coefficient;
        telemetry.lift_force_n = multiply(lift_direction, lift_magnitude);

        const double induced_drag =
            (telemetry.lift_coefficient * telemetry.lift_coefficient) /
            (std::numbers::pi * parameters.aspect_ratio * parameters.oswald_efficiency);
        telemetry.drag_coefficient = parameters.profile_drag_coefficient + induced_drag;
        const double wing_drag = q * parameters.wing_area_m2 * telemetry.drag_coefficient;
        const double parasite_drag = q * parameters.frontal_area_m2 *
                                     parameters.parasite_drag_coefficient;
        telemetry.drag_force_n = multiply(flow_direction, -(wing_drag + parasite_drag));
    }

    telemetry.total_force_n = add(
        add(telemetry.weight_force_n, telemetry.lift_force_n),
        add(telemetry.drag_force_n, telemetry.thrust_force_n));

    return finite(telemetry.total_force_n) && finite(telemetry.lift_force_n) &&
           finite(telemetry.drag_force_n) && finite(telemetry.thrust_force_n);
}

bool step_flight(
    FlightState& state,
    const FlightEnvironment& environment,
    const FlightParameters& parameters,
    const FlightControl& control,
    double delta_time_s,
    AeroTelemetry* telemetry) noexcept
{
    if (!std::isfinite(delta_time_s) || delta_time_s <= 0.0 || delta_time_s > 0.1)
    {
        return false;
    }

    AeroTelemetry forces{};
    if (!evaluate_flight_forces(state, environment, parameters, control, forces))
    {
        return false;
    }

    // Work on a copy so a numerical failure never leaves a half-updated state.
    FlightState next_state = state;
    const Vec3 acceleration = multiply(forces.total_force_n, 1.0 / parameters.mass_kg);
    next_state.velocity_mps = add(
        next_state.velocity_mps, multiply(acceleration, delta_time_s));

    if (environment.ground_plane_enabled && state.grounded)
    {
        const double ground_yaw = state.orientation.yaw_rad;
        const double ground_acceleration =
            control.ground_throttle >= 0.0
                ? parameters.ground_acceleration_mps2
                : parameters.ground_braking_mps2;
        const double ground_delta =
            std::clamp(control.ground_throttle, -1.0, 1.0) *
            ground_acceleration * delta_time_s;
        next_state.velocity_mps.x += std::cos(ground_yaw) * ground_delta;
        next_state.velocity_mps.y += std::sin(ground_yaw) * ground_delta;
    }

    next_state.position_m = add(
        next_state.position_m, multiply(next_state.velocity_mps, delta_time_s));

    if (environment.ground_plane_enabled)
    {
        const double contact_height =
            environment.ground_height_m + parameters.ground_clearance_m;
        if (state.grounded)
        {
            // Require a fresh wingbeat press after landing. Releasing below the
            // takeoff threshold arms the next launch, but cannot launch this step.
            if (control.wingbeat < parameters.minimum_takeoff_wingbeat)
            {
                next_state.takeoff_armed = true;
            }

            const bool can_take_off =
                state.takeoff_armed &&
                control.wingbeat >= parameters.minimum_takeoff_wingbeat &&
                forces.airspeed_mps >= parameters.minimum_takeoff_speed_mps &&
                forces.total_force_n.z > 0.0;
            if (can_take_off)
            {
                next_state.grounded = false;
                next_state.takeoff_armed = false;
            }
            else
            {
                next_state.grounded = true;
                next_state.position_m.z = contact_height;
                next_state.velocity_mps.z = 0.0;

                const double horizontal_speed = std::hypot(
                    next_state.velocity_mps.x, next_state.velocity_mps.y);
                if (horizontal_speed > kEpsilon)
                {
                    const double remaining_speed = std::max(
                        0.0,
                        horizontal_speed -
                            parameters.ground_roll_resistance_mps2 * delta_time_s);
                    const double speed_scale = remaining_speed / horizontal_speed;
                    next_state.velocity_mps.x *= speed_scale;
                    next_state.velocity_mps.y *= speed_scale;
                }

                const double yaw = next_state.orientation.yaw_rad;
                const double right_x = -std::sin(yaw);
                const double right_y = std::cos(yaw);
                const double lateral_speed =
                    next_state.velocity_mps.x * right_x +
                    next_state.velocity_mps.y * right_y;
                const double lateral_blend = std::clamp(
                    parameters.ground_lateral_friction_per_s * delta_time_s,
                    0.0,
                    1.0);
                next_state.velocity_mps.x -= right_x * lateral_speed * lateral_blend;
                next_state.velocity_mps.y -= right_y * lateral_speed * lateral_blend;

                const double steering_speed_factor = std::clamp(
                    horizontal_speed / 1.5, 0.25, 1.0);
                next_state.orientation.yaw_rad = wrap_angle(
                    next_state.orientation.yaw_rad +
                    std::clamp(control.ground_steer, -1.0, 1.0) *
                        parameters.ground_turn_rate_rad_s *
                        steering_speed_factor * delta_time_s);
                const double ground_pitch_delta =
                    std::clamp(control.ground_pitch, -1.0, 1.0) *
                    parameters.ground_pitch_rate_rad_s * delta_time_s;
                next_state.orientation.pitch_rad = std::clamp(
                    state.orientation.pitch_rad + ground_pitch_delta,
                    0.0,
                    parameters.maximum_ground_pitch_rad);
                next_state.orientation.roll_rad = 0.0;
                next_state.angular_velocity_rad_s.x = 0.0;
                next_state.angular_velocity_rad_s.y = 0.0;
                next_state.angular_velocity_rad_s.z = 0.0;
            }
        }
        else if (next_state.position_m.z <= contact_height &&
                 next_state.velocity_mps.z <= 0.0)
        {
            next_state.grounded = true;
            next_state.position_m.z = contact_height;
            next_state.velocity_mps.z = 0.0;
        }
    }

    const bool using_ground_controls =
        environment.ground_plane_enabled && state.grounded;
    const Vec3 angular_torque{
        using_ground_controls ? 0.0 :
            clamp_control(control.pitch, -1.0, 1.0) * parameters.control_torque_nm.x,
        using_ground_controls ? 0.0 :
            clamp_control(control.roll, -1.0, 1.0) * parameters.control_torque_nm.y,
        using_ground_controls ? 0.0 :
            clamp_control(control.yaw, -1.0, 1.0) * parameters.control_torque_nm.z};
    const Vec3 angular_damping = multiply(
        next_state.angular_velocity_rad_s, parameters.angular_damping_nm_per_rad_s);
    const Vec3 angular_acceleration{
        (angular_torque.x - angular_damping.x) / parameters.moment_of_inertia_kg_m2.x,
        (angular_torque.y - angular_damping.y) / parameters.moment_of_inertia_kg_m2.y,
        (angular_torque.z - angular_damping.z) / parameters.moment_of_inertia_kg_m2.z};

    next_state.angular_velocity_rad_s = add(
        next_state.angular_velocity_rad_s, multiply(angular_acceleration, delta_time_s));
    next_state.orientation.pitch_rad = std::clamp(
        next_state.orientation.pitch_rad + next_state.angular_velocity_rad_s.x * delta_time_s,
        -kMaximumPitchRad, kMaximumPitchRad);
    next_state.orientation.roll_rad = wrap_angle(
        next_state.orientation.roll_rad + next_state.angular_velocity_rad_s.y * delta_time_s);
    next_state.orientation.yaw_rad = wrap_angle(
        next_state.orientation.yaw_rad + next_state.angular_velocity_rad_s.z * delta_time_s);

    if (!finite(next_state))
    {
        return false;
    }

    state = next_state;
    if (telemetry != nullptr)
    {
        *telemetry = forces;
    }
    return true;
}
} // namespace bg3::simulation

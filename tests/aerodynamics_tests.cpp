#include "simulation/aerodynamics.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <string_view>

namespace
{
using namespace bg3::simulation;

bool nearly_equal(double a, double b, double tolerance = 1.0e-6)
{
    return std::abs(a - b) <= tolerance;
}

int fail(std::string_view message)
{
    std::cerr << "FAIL: " << message << '\n';
    return 1;
}

int test_gravity_at_rest()
{
    FlightState state{};
    FlightEnvironment environment{};
    FlightParameters parameters{};
    FlightControl control{};
    AeroTelemetry telemetry{};

    if (!evaluate_flight_forces(state, environment, parameters, control, telemetry))
        return fail("gravity test: force evaluation rejected valid input");
    if (!nearly_equal(telemetry.total_force_n.z, -parameters.mass_kg * 9.80665))
        return fail("gravity test: weight force is incorrect");
    if (!nearly_equal(telemetry.airspeed_mps, 0.0))
        return fail("gravity test: stationary bird has non-zero airspeed");
    return 0;
}

int test_lift_and_drag()
{
    FlightState state{};
    state.velocity_mps = {10.0, 0.0, 0.0};
    state.orientation.pitch_rad = 0.12;

    FlightEnvironment environment{};
    FlightParameters parameters{};
    FlightControl control{};
    AeroTelemetry telemetry{};

    if (!evaluate_flight_forces(state, environment, parameters, control, telemetry))
        return fail("lift test: force evaluation rejected valid input");
    if (!(telemetry.lift_force_n.z > 0.0))
        return fail("lift test: positive angle of attack did not create upward lift");
    if (!(telemetry.drag_force_n.x < 0.0))
        return fail("drag test: drag does not oppose forward motion");
    if (!(telemetry.airspeed_mps > 9.99 && telemetry.airspeed_mps < 10.01))
        return fail("airspeed test: relative airspeed is incorrect");
    return 0;
}

int test_wind_relative_velocity()
{
    FlightState state{};
    state.velocity_mps = {10.0, 0.0, 0.0};

    FlightEnvironment environment{};
    environment.wind_velocity_mps = {10.0, 0.0, 0.0};

    FlightParameters parameters{};
    FlightControl control{};
    AeroTelemetry telemetry{};
    if (!evaluate_flight_forces(state, environment, parameters, control, telemetry))
        return fail("wind test: force evaluation rejected valid input");
    if (!nearly_equal(telemetry.airspeed_mps, 0.0))
        return fail("wind test: matching wind and ground speed must produce zero airspeed");
    if (!nearly_equal(telemetry.drag_force_n.x, 0.0))
        return fail("wind test: zero relative airspeed produced drag");
    return 0;
}

int test_wingbeat_thrust()
{
    FlightState state{};
    FlightParameters parameters{};
    FlightEnvironment environment{};
    FlightControl control{};
    control.wingbeat = 1.0;

    AeroTelemetry telemetry{};
    if (!evaluate_flight_forces(state, environment, parameters, control, telemetry))
        return fail("thrust test: force evaluation rejected valid input");
    if (!nearly_equal(telemetry.thrust_force_n.x, parameters.max_wing_thrust_n))
        return fail("thrust test: full wingbeat did not produce configured thrust");
    return 0;
}

int test_fixed_step_integration()
{
    FlightState state{};
    FlightEnvironment environment{};
    FlightParameters parameters{};
    FlightControl control{};
    constexpr double dt = 1.0 / 120.0;

    if (!step_flight(state, environment, parameters, control, dt))
        return fail("integration test: fixed step failed");
    if (!(state.velocity_mps.z < 0.0 && state.position_m.z < 0.0))
        return fail("integration test: gravity did not move the bird downward");
    if (!nearly_equal(state.velocity_mps.z, -9.80665 * dt, 1.0e-8))
        return fail("integration test: semi-implicit velocity update is incorrect");
    return 0;
}

int test_control_torque_and_invalid_parameters()
{
    FlightState state{};
    FlightEnvironment environment{};
    FlightParameters parameters{};
    FlightControl control{};
    control.pitch = 1.0;

    if (!step_flight(state, environment, parameters, control, 1.0 / 120.0))
        return fail("control test: valid pitch command failed");
    if (!(state.orientation.pitch_rad > 0.0 && state.angular_velocity_rad_s.x > 0.0))
        return fail("control test: pitch command did not rotate the bird upward");

    const FlightState before = state;
    parameters.mass_kg = 0.0;
    if (step_flight(state, environment, parameters, control, 1.0 / 120.0))
        return fail("parameter test: zero mass was accepted");
    if (!nearly_equal(state.orientation.pitch_rad, before.orientation.pitch_rad) ||
        !nearly_equal(state.velocity_mps.z, before.velocity_mps.z))
        return fail("parameter test: rejected step modified the state");
    return 0;
}

int test_ground_contact_takeoff_and_landing()
{
    FlightEnvironment environment{};
    environment.ground_plane_enabled = true;
    FlightParameters parameters{};
    FlightState state{};
    state.position_m.z = parameters.ground_clearance_m;
    state.orientation.pitch_rad = 0.15;
    state.grounded = true;

    FlightControl control{};
    control.wingbeat = 1.0;
    if (!step_flight(state, environment, parameters, control, 1.0 / 120.0))
        return fail("ground test: initial grounded step failed");
    if (!state.grounded ||
        !nearly_equal(state.position_m.z, parameters.ground_clearance_m) ||
        !nearly_equal(state.velocity_mps.z, 0.0))
        return fail("ground test: bird left the ground before reaching takeoff speed");

    bool took_off = false;
    for (int step = 0; step < 1200; ++step)
    {
        if (!step_flight(state, environment, parameters, control, 1.0 / 120.0))
            return fail("ground test: takeoff run failed");
        if (!state.grounded)
        {
            took_off = true;
            break;
        }
    }
    if (!took_off || !(state.position_m.z > parameters.ground_clearance_m))
        return fail("ground test: sufficient wingbeat and lift did not produce takeoff");

    FlightState landing{};
    landing.position_m.z = parameters.ground_clearance_m + 0.1;
    landing.velocity_mps = {2.0, 0.0, -3.0};
    if (!step_flight(landing, environment, parameters, FlightControl{}, 0.1))
        return fail("ground test: landing step failed");
    if (!landing.grounded ||
        !nearly_equal(landing.position_m.z, parameters.ground_clearance_m) ||
        !nearly_equal(landing.velocity_mps.z, 0.0))
        return fail("ground test: descending bird did not settle on the contact plane");

    FlightEnvironment invalid_environment = environment;
    invalid_environment.ground_height_m =
        std::numeric_limits<double>::quiet_NaN();
    const FlightState before = landing;
    if (step_flight(
            landing, invalid_environment, parameters, FlightControl{}, 1.0 / 120.0))
        return fail("ground test: non-finite ground height was accepted");
    if (!nearly_equal(landing.position_m.z, before.position_m.z) ||
        !landing.grounded)
        return fail("ground test: rejected ground step modified the state");
    return 0;
}

int test_takeoff_requires_release_after_landing()
{
    FlightEnvironment environment{};
    environment.ground_plane_enabled = true;
    FlightParameters parameters{};
    FlightState state{};
    state.position_m.z = parameters.ground_clearance_m;
    state.orientation.pitch_rad = 0.15;
    state.grounded = true;

    FlightControl control{};
    control.wingbeat = 1.0;
    bool took_off = false;
    for (int step = 0; step < 1200; ++step)
    {
        if (!step_flight(state, environment, parameters, control, 1.0 / 120.0))
            return fail("takeoff re-arm test: initial takeoff run failed");
        if (!state.grounded)
        {
            took_off = true;
            break;
        }
    }
    if (!took_off || state.takeoff_armed)
        return fail("takeoff re-arm test: launch should consume the takeoff latch");

    // Put the airborne bird into a controlled landing approach at a speed
    // where it would otherwise be able to lift off again immediately.
    state.position_m.z = parameters.ground_clearance_m + 0.01;
    state.velocity_mps = {15.0, 0.0, -2.0};
    state.orientation.pitch_rad = 0.15;
    state.grounded = false;

    AeroTelemetry approach_forces{};
    if (!evaluate_flight_forces(
            state, environment, parameters, control, approach_forces))
        return fail("takeoff re-arm test: landing approach force evaluation failed");
    if (approach_forces.airspeed_mps < parameters.minimum_takeoff_speed_mps ||
        approach_forces.total_force_n.z <= 0.0)
        return fail("takeoff re-arm test: landing setup must be capable of an immediate re-launch");

    if (!step_flight(state, environment, parameters, control, 0.01))
        return fail("takeoff re-arm test: landing contact step failed");
    if (!state.grounded || state.takeoff_armed)
        return fail("takeoff re-arm test: landing should remain disarmed while wingbeat is held");

    if (!step_flight(state, environment, parameters, control, 1.0 / 120.0))
        return fail("takeoff re-arm test: held-wingbeat ground step failed");
    if (!state.grounded)
        return fail("takeoff re-arm test: held wingbeat must not cause an automatic bounce");

    control.wingbeat = 0.0;
    if (!step_flight(state, environment, parameters, control, 1.0 / 120.0))
        return fail("takeoff re-arm test: wingbeat release step failed");
    if (!state.grounded || !state.takeoff_armed)
        return fail("takeoff re-arm test: releasing wingbeat on the ground should re-arm launch");

    control.wingbeat = 1.0;
    if (!step_flight(state, environment, parameters, control, 1.0 / 120.0))
        return fail("takeoff re-arm test: deliberate second launch failed");
    if (state.grounded || state.takeoff_armed)
        return fail("takeoff re-arm test: a fresh wingbeat press should permit the next launch");
    return 0;
}

int test_ground_driving_and_steering()
{
    FlightEnvironment environment{};
    environment.ground_plane_enabled = true;
    FlightParameters parameters{};
    FlightState state{};
    state.position_m.z = parameters.ground_clearance_m;
    state.velocity_mps = {1.0, 0.0, 0.0};
    state.grounded = true;

    FlightControl control{};
    control.ground_throttle = 1.0;
    control.ground_steer = 1.0;
    control.ground_pitch = 1.0;
    if (!step_flight(state, environment, parameters, control, 0.1))
        return fail("ground driving test: forward/steer step failed");
    if (!state.grounded ||
        !(state.velocity_mps.x > 1.0) ||
        !(state.orientation.yaw_rad > 0.0))
        return fail("ground driving test: throttle did not accelerate and steering did not turn");
    if (!(state.orientation.pitch_rad > 0.0) ||
        !(state.orientation.pitch_rad <= parameters.maximum_ground_pitch_rad) ||
        !nearly_equal(state.orientation.roll_rad, 0.0))
        return fail("ground driving test: nose pitch should be bounded and roll should stay level");

    const double forward_speed = state.velocity_mps.x;
    const double raised_pitch = state.orientation.pitch_rad;
    const double yaw_after_turn = state.orientation.yaw_rad;
    control.ground_throttle = -1.0;
    control.ground_steer = -1.0;
    control.ground_pitch = -1.0;
    if (!step_flight(state, environment, parameters, control, 0.1))
        return fail("ground driving test: reverse/steer step failed");
    if (!(state.velocity_mps.x < forward_speed) ||
        !(state.orientation.yaw_rad < yaw_after_turn) ||
        !(state.orientation.pitch_rad < raised_pitch))
        return fail("ground driving test: reverse input, opposite steering, or nose lowering had no effect");

    control.ground_throttle = std::numeric_limits<double>::quiet_NaN();
    const FlightState before = state;
    if (step_flight(state, environment, parameters, control, 1.0 / 120.0))
        return fail("ground driving test: non-finite throttle was accepted");
    if (!nearly_equal(state.position_m.x, before.position_m.x) ||
        !nearly_equal(state.orientation.yaw_rad, before.orientation.yaw_rad))
        return fail("ground driving test: invalid throttle modified flight state");
    return 0;
}

int test_stall_and_invalid_delta()
{
    FlightState state{};
    state.velocity_mps = {10.0, 0.0, 0.0};
    state.orientation.pitch_rad = 0.65;

    FlightEnvironment environment{};
    FlightParameters parameters{};
    FlightControl control{};
    AeroTelemetry stalled{};
    if (!evaluate_flight_forces(state, environment, parameters, control, stalled))
        return fail("stall test: force evaluation rejected valid input");
    if (!stalled.stalled)
        return fail("stall test: high angle of attack was not marked stalled");

    const FlightState before = state;
    if (step_flight(state, environment, parameters, control, 0.2))
        return fail("delta-time test: oversized integration step was accepted");
    if (!nearly_equal(state.position_m.x, before.position_m.x) ||
        !nearly_equal(state.velocity_mps.x, before.velocity_mps.x))
        return fail("delta-time test: rejected step modified the state");
    return 0;
}
} // namespace

int main()
{
    if (test_gravity_at_rest() != 0 ||
        test_lift_and_drag() != 0 ||
        test_wind_relative_velocity() != 0 ||
        test_wingbeat_thrust() != 0 ||
        test_fixed_step_integration() != 0 ||
        test_ground_contact_takeoff_and_landing() != 0 ||
        test_takeoff_requires_release_after_landing() != 0 ||
        test_ground_driving_and_steering() != 0 ||
        test_control_torque_and_invalid_parameters() != 0 ||
        test_stall_and_invalid_delta() != 0)
    {
        return 1;
    }

    std::cout << "All Bird Game 3 aerodynamics tests passed.\n";
    return 0;
}

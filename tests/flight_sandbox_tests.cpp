#include "simulation/flight_sandbox.hpp"

#include <cmath>
#include <iostream>
#include <limits>

namespace
{
bool require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "Flight sandbox test failed: " << message << '\n';
        return false;
    }
    return true;
}

bool near(double actual, double expected, double tolerance = 1.0e-8)
{
    return std::abs(actual - expected) <= tolerance;
}

bool test_controls_are_clamped_and_non_finite_input_is_rejected()
{
    bg3::simulation::FlightSandbox sandbox;

    const bg3::simulation::FlightControl requested{
        2.0,
        3.0,
        -3.0,
        0.5
    };
    if (!require(sandbox.set_controls(requested), "valid controls should be accepted"))
    {
        return false;
    }

    const auto& controls = sandbox.controls();
    if (!require(near(controls.wingbeat, 1.0), "wingbeat should clamp to 1") ||
        !require(near(controls.pitch, 1.0), "pitch should clamp to 1") ||
        !require(near(controls.roll, -1.0), "roll should clamp to -1") ||
        !require(near(controls.yaw, 0.5), "yaw should remain in range"))
    {
        return false;
    }

    bg3::simulation::FlightControl ground_controls{};
    ground_controls.ground_throttle = 2.0;
    ground_controls.ground_steer = -2.0;
    ground_controls.ground_pitch = 2.0;
    if (!require(sandbox.set_controls(ground_controls),
                 "ground movement controls should be accepted"))
    {
        return false;
    }
    if (!require(near(sandbox.controls().ground_throttle, 1.0),
                 "ground throttle should clamp to 1") ||
        !require(near(sandbox.controls().ground_steer, -1.0),
                 "ground steering should clamp to -1") ||
        !require(near(sandbox.controls().ground_pitch, 1.0),
                 "ground pitch should clamp to 1"))
    {
        return false;
    }

    const bg3::simulation::FlightControl invalid{
        0.0,
        std::numeric_limits<double>::quiet_NaN(),
        0.0,
        0.0
    };
    if (!require(!sandbox.set_controls(invalid), "NaN flight controls should be rejected"))
    {
        return false;
    }
    ground_controls.ground_throttle = std::numeric_limits<double>::quiet_NaN();
    if (!require(!sandbox.set_controls(ground_controls),
                 "NaN ground throttle should be rejected"))
    {
        return false;
    }
    ground_controls.ground_throttle = 0.0;
    ground_controls.ground_pitch = std::numeric_limits<double>::quiet_NaN();
    return require(!sandbox.set_controls(ground_controls),
                   "NaN ground pitch should be rejected");
}

bool test_fixed_step_advances_a_finite_flight_state()
{
    bg3::simulation::FlightSandbox sandbox;
    bg3::simulation::FlightControl controls{};
    controls.wingbeat = 0.55;
    controls.pitch = 0.05;
    controls.roll = 0.1;
    if (!require(sandbox.set_controls(controls), "flight controls should be accepted"))
    {
        return false;
    }

    std::uint32_t steps = 0;
    for (int frame = 0; frame < 60; ++frame)
    {
        const auto result = sandbox.advance(1.0 / 60.0);
        if (!require(!result.invalid_input && !result.callback_failed,
                     "60 Hz update should succeed"))
        {
            return false;
        }
        steps += result.steps_executed;
    }

    const auto& state = sandbox.state();
    const auto& telemetry = sandbox.telemetry();
    return require(steps == 120, "two 120 Hz steps should run per 60 Hz frame") &&
           require(state.position_m.x > 0.0, "bird should move forward") &&
           require(std::isfinite(state.position_m.z), "bird altitude should remain finite") &&
           require(telemetry.airspeed_mps > 0.0, "aerodynamic telemetry should update");
}

bool test_fixed_step_is_independent_of_render_frame_partition()
{
    bg3::simulation::FlightSandbox sixty_hz;
    bg3::simulation::FlightSandbox one_twenty_hz;

    bg3::simulation::FlightControl controls{};
    controls.wingbeat = 0.4;
    controls.pitch = 0.08;
    controls.yaw = -0.05;
    if (!require(sixty_hz.set_controls(controls), "60 Hz controls should be accepted") ||
        !require(one_twenty_hz.set_controls(controls), "120 Hz controls should be accepted"))
    {
        return false;
    }

    for (int frame = 0; frame < 60; ++frame)
    {
        const auto result = sixty_hz.advance(1.0 / 60.0);
        if (!require(!result.invalid_input && !result.callback_failed,
                     "60 Hz simulation should advance"))
        {
            return false;
        }
    }
    for (int frame = 0; frame < 120; ++frame)
    {
        const auto result = one_twenty_hz.advance(1.0 / 120.0);
        if (!require(!result.invalid_input && !result.callback_failed,
                     "120 Hz simulation should advance"))
        {
            return false;
        }
    }

    const auto& a = sixty_hz.state();
    const auto& b = one_twenty_hz.state();
    return require(near(a.position_m.x, b.position_m.x, 1.0e-7),
                   "forward position should match at different render rates") &&
           require(near(a.position_m.z, b.position_m.z, 1.0e-7),
                   "altitude should match at different render rates") &&
           require(near(a.orientation.pitch_rad, b.orientation.pitch_rad, 1.0e-7),
                   "pitch should match at different render rates") &&
           require(near(sixty_hz.wingbeat_phase_rad(), one_twenty_hz.wingbeat_phase_rad(), 1.0e-7),
                   "wingbeat phase should match at different render rates");
}

bool test_sandbox_starts_grounded_and_emits_takeoff_event()
{
    bg3::simulation::FlightSandbox sandbox;
    const auto& initial = sandbox.state();
    if (!require(initial.grounded, "sandbox should begin on the ground") ||
        !require(near(initial.position_m.z, 0.25),
                 "grounded bird origin should include its ground clearance") ||
        !require(sandbox.contact_event() == bg3::simulation::FlightContactEvent::none,
                 "sandbox reset should clear contact events"))
    {
        return false;
    }

    bg3::simulation::FlightControl controls{};
    controls.wingbeat = 1.0;
    controls.ground_pitch = 1.0;
    if (!require(sandbox.set_controls(controls), "takeoff controls should be accepted"))
    {
        return false;
    }

    bool observed_takeoff = false;
    for (int frame = 0; frame < 600; ++frame)
    {
        const auto result = sandbox.advance(1.0 / 60.0);
        if (!require(!result.invalid_input && !result.callback_failed,
                     "ground run should advance without a simulation error"))
        {
            return false;
        }
        if (sandbox.contact_event() == bg3::simulation::FlightContactEvent::takeoff)
        {
            observed_takeoff = true;
            break;
        }
    }

    if (!require(observed_takeoff, "sandbox should emit a takeoff event when it leaves the ground") ||
        !require(!sandbox.state().grounded, "takeoff event should leave the bird airborne"))
    {
        return false;
    }

    const auto next_frame = sandbox.advance(1.0 / 60.0);
    return require(!next_frame.invalid_input && !next_frame.callback_failed,
                   "post-takeoff frame should advance") &&
           require(sandbox.contact_event() == bg3::simulation::FlightContactEvent::none,
                   "contact event should be consumed by the frame that observes it");
}

bool test_wingbeat_phase_uses_fixed_simulation_time()
{
    bg3::simulation::FlightSandbox idle;
    for (int frame = 0; frame < 15; ++frame)
    {
        const auto result = idle.advance(1.0 / 60.0);
        if (!require(!result.invalid_input && !result.callback_failed,
                     "idle simulation should advance"))
        {
            return false;
        }
    }
    if (!require(near(idle.wingbeat_phase_rad(), 0.0),
                 "phase should not advance when wingbeat is inactive"))
    {
        return false;
    }

    bg3::simulation::FlightSandbox flapping;
    bg3::simulation::FlightControl controls{};
    controls.wingbeat = 1.0;
    if (!require(flapping.set_controls(controls), "wingbeat control should be accepted"))
    {
        return false;
    }

    for (int frame = 0; frame < 15; ++frame)
    {
        const auto result = flapping.advance(1.0 / 60.0);
        if (!require(!result.invalid_input && !result.callback_failed,
                     "flapping simulation should advance"))
        {
            return false;
        }
    }

    const double phase = flapping.wingbeat_phase_rad();
    if (!require(near(std::cos(phase), -1.0, 1.0e-7),
                 "six-Hz wingbeat should complete one and a half cycles in 0.25 seconds"))
    {
        return false;
    }

    flapping.reset();
    return require(near(flapping.wingbeat_phase_rad(), 0.0),
                   "reset should return wingbeat phase to zero");
}

bool test_wingbeat_phase_is_interpolated_for_rendering()
{
    bg3::simulation::FlightSandbox sandbox;
    bg3::simulation::FlightControl controls{};
    controls.wingbeat = 1.0;
    if (!require(sandbox.set_controls(controls), "wingbeat control should be accepted"))
    {
        return false;
    }

    const auto result = sandbox.advance(1.5 / 120.0);
    if (!require(!result.invalid_input && !result.callback_failed,
                 "partial-step wingbeat update should succeed") ||
        !require(result.steps_executed == 1, "one full simulation step should execute"))
    {
        return false;
    }

    constexpr double kExpectedPhase = 3.0 * 3.14159265358979323846 / 20.0;
    const double renderPhase = sandbox.interpolated_wingbeat_phase_rad();
    return require(near(std::sin(renderPhase), std::sin(kExpectedPhase), 1.0e-7),
                   "wingbeat phase should include the fractional render remainder");
}

bool test_visual_wingbeat_amount_eases_in_and_out()
{
    bg3::simulation::FlightSandbox sandbox;
    bg3::simulation::FlightControl controls{};
    controls.wingbeat = 1.0;
    if (!require(sandbox.set_controls(controls), "wingbeat control should be accepted"))
    {
        return false;
    }

    // Leave half a fixed-step remainder so the rendered value interpolates
    // between the previous and newly advanced envelope values.
    auto result = sandbox.advance(1.5 / 120.0);
    const double first_amount = sandbox.interpolated_wingbeat_amount();
    if (!require(!result.invalid_input && !result.callback_failed,
                 "first wingbeat envelope step should advance") ||
        !require(first_amount > 0.0 && first_amount < 1.0,
                 "visual wingbeat should ease in instead of snapping to full amplitude"))
    {
        return false;
    }

    for (int frame = 0; frame < 8; ++frame)
    {
        result = sandbox.advance(1.0 / 60.0);
        if (!require(!result.invalid_input && !result.callback_failed,
                     "wingbeat envelope should continue advancing"))
        {
            return false;
        }
    }
    if (!require(near(sandbox.interpolated_wingbeat_amount(), 1.0, 1.0e-7),
                 "visual wingbeat should reach full amplitude smoothly"))
    {
        return false;
    }

    const double phase_before_release = sandbox.wingbeat_phase_rad();
    controls.wingbeat = 0.0;
    if (!require(sandbox.set_controls(controls), "wingbeat release should be accepted"))
    {
        return false;
    }
    result = sandbox.advance(1.5 / 120.0);
    const double released_amount = sandbox.interpolated_wingbeat_amount();
    if (!require(!result.invalid_input && !result.callback_failed,
                 "wingbeat release step should advance") ||
        !require(released_amount > 0.0 && released_amount < 1.0,
                 "visual wingbeat should ease out instead of snapping to bind pose") ||
        !require(near(sandbox.wingbeat_phase_rad(), phase_before_release, 1.0e-7),
                 "wingbeat phase should hold while the wings blend back to neutral"))
    {
        return false;
    }

    for (int frame = 0; frame < 8; ++frame)
    {
        result = sandbox.advance(1.0 / 60.0);
        if (!require(!result.invalid_input && !result.callback_failed,
                     "wingbeat release envelope should continue advancing"))
        {
            return false;
        }
    }
    return require(near(sandbox.interpolated_wingbeat_amount(), 0.0, 1.0e-7),
                   "visual wingbeat should return fully to the bind-pose blend");
}

bool test_interpolated_state_stays_between_fixed_steps()
{
    bg3::simulation::FlightSandbox sandbox;
    bg3::simulation::FlightControl controls{};
    controls.wingbeat = 1.0;
    if (!require(sandbox.set_controls(controls), "controls should be accepted"))
    {
        return false;
    }

    const double start_x = sandbox.state().position_m.x;
    const auto result = sandbox.advance(1.5 / 120.0);
    const auto interpolated = sandbox.interpolated_state();
    const double end_x = sandbox.state().position_m.x;

    const double visual_wingbeat_amount =
        sandbox.interpolated_wingbeat_amount();
    return require(result.steps_executed == 1, "one whole fixed step should execute") &&
           require(result.interpolation_alpha > 0.49 && result.interpolation_alpha < 0.51,
                   "remainder should interpolate by about one half") &&
           require(interpolated.position_m.x > start_x &&
                   interpolated.position_m.x < end_x,
                   "interpolated position should lie between previous and current states") &&
           require(near(visual_wingbeat_amount, 1.0 / 30.0, 1.0e-7),
                   "visual wingbeat blend should also interpolate across the fixed-step remainder");
}
} // namespace

int main()
{
    if (!test_controls_are_clamped_and_non_finite_input_is_rejected() ||
        !test_fixed_step_advances_a_finite_flight_state() ||
        !test_fixed_step_is_independent_of_render_frame_partition() ||
        !test_interpolated_state_stays_between_fixed_steps() ||
        !test_sandbox_starts_grounded_and_emits_takeoff_event() ||
        !test_wingbeat_phase_is_interpolated_for_rendering() ||
        !test_wingbeat_phase_uses_fixed_simulation_time() ||
        !test_visual_wingbeat_amount_eases_in_and_out())
    {
        return 1;
    }

    std::cout << "All flight sandbox tests passed.\n";
    return 0;
}

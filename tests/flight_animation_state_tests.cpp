#include "simulation/flight_animation_state.hpp"

#include <cmath>
#include <iostream>
#include <string_view>
#include <limits>

namespace
{
using bg3::simulation::AeroTelemetry;
using bg3::simulation::FlightAnimationState;
using bg3::simulation::FlightAnimationStateController;

bool require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "Flight animation state test failed: " << message << '\n';
        return false;
    }
    return true;
}

bool test_idle_and_glide_use_airspeed_hysteresis()
{
    FlightAnimationStateController controller;
    AeroTelemetry telemetry{};

    if (!require(controller.update(telemetry, 0.0) == FlightAnimationState::idle,
                 "stationary bird should start in idle"))
    {
        return false;
    }

    telemetry.airspeed_mps = 1.2;
    if (!require(controller.update(telemetry, 0.0) == FlightAnimationState::idle,
                 "idle should remain active below its higher exit threshold"))
    {
        return false;
    }

    telemetry.airspeed_mps = 1.61;
    if (!require(controller.update(telemetry, 0.0) == FlightAnimationState::gliding,
                 "airspeed above the exit threshold should select glide"))
    {
        return false;
    }

    telemetry.airspeed_mps = 1.1;
    if (!require(controller.update(telemetry, 0.0) == FlightAnimationState::gliding,
                 "glide should remain active above its lower idle-entry threshold"))
    {
        return false;
    }

    telemetry.airspeed_mps = 0.79;
    return require(controller.update(telemetry, 0.0) == FlightAnimationState::idle,
                   "low airspeed should return the controller to idle");
}

bool test_flapping_uses_smoothed_weight_with_hysteresis()
{
    FlightAnimationStateController controller;
    AeroTelemetry telemetry{};
    telemetry.airspeed_mps = 12.0;

    if (!require(controller.update(telemetry, 0.08) == FlightAnimationState::flapping,
                 "wingbeat above the entry threshold should select flap"))
    {
        return false;
    }

    if (!require(controller.update(telemetry, 0.05) == FlightAnimationState::flapping,
                 "flap should remain selected while its envelope eases down"))
    {
        return false;
    }

    if (!require(controller.update(telemetry, 0.02) == FlightAnimationState::gliding,
                 "flap should exit below its lower threshold"))
    {
        return false;
    }

    return require(controller.update(telemetry, 0.08) == FlightAnimationState::flapping,
                   "flap should be selected again when the envelope rises");
}

bool test_stall_has_priority_and_recovers()
{
    FlightAnimationStateController controller;
    AeroTelemetry telemetry{};
    telemetry.airspeed_mps = 10.0;
    telemetry.stalled = true;

    if (!require(controller.update(telemetry, 1.0) == FlightAnimationState::stalled,
                 "stall should override the wingbeat state"))
    {
        return false;
    }

    telemetry.stalled = false;
    if (!require(controller.update(telemetry, 0.0) == FlightAnimationState::gliding,
                 "clearing stall should return to glide at normal airspeed"))
    {
        return false;
    }

    return require(controller.state() == FlightAnimationState::gliding,
                   "state accessor should report the latest selection");
}

bool test_non_finite_inputs_are_sanitized()
{
    FlightAnimationStateController controller;
    AeroTelemetry telemetry{};
    telemetry.airspeed_mps = std::numeric_limits<double>::quiet_NaN();

    if (!require(controller.update(
                     telemetry,
                     std::numeric_limits<double>::quiet_NaN()) ==
                     FlightAnimationState::idle,
                 "non-finite inputs should safely fall back to idle"))
    {
        return false;
    }

    telemetry.airspeed_mps = 15.0;
    if (!require(controller.update(telemetry, 2.0) == FlightAnimationState::flapping,
                 "wingbeat weight should be clamped to its valid range"))
    {
        return false;
    }

    controller.reset();
    return require(controller.state() == FlightAnimationState::idle,
                   "reset should restore the idle state");
}

bool test_ground_contact_events_drive_one_shot_states()
{
    FlightAnimationStateController controller;
    AeroTelemetry telemetry{};
    telemetry.airspeed_mps = 12.0;

    if (!require(controller.update(telemetry, 0.0, true) ==
                     FlightAnimationState::idle,
                 "stationary grounded bird should select idle even with airspeed telemetry"))
    {
        return false;
    }

    if (!require(controller.update(
                     telemetry, 0.0, true,
                     bg3::simulation::FlightContactEvent::none,
                     true, true) == FlightAnimationState::walking,
                 "moving grounded bird should select the ground-walk animation"))
    {
        return false;
    }

    if (!require(controller.update(
                     telemetry, 0.0, true,
                     bg3::simulation::FlightContactEvent::none,
                     true, false) == FlightAnimationState::idle,
                 "stopping on the ground should return to idle"))
    {
        return false;
    }

    if (!require(controller.update(
                     telemetry, 1.0, false,
                     bg3::simulation::FlightContactEvent::takeoff, false) ==
                     FlightAnimationState::takeoff,
                 "takeoff contact event should select takeoff animation"))
    {
        return false;
    }

    if (!require(controller.update(telemetry, 1.0, false,
                                   bg3::simulation::FlightContactEvent::none,
                                   false) == FlightAnimationState::takeoff,
                 "takeoff state should persist until its one-shot clip finishes"))
    {
        return false;
    }

    if (!require(controller.update(telemetry, 1.0, false,
                                   bg3::simulation::FlightContactEvent::none,
                                   true) == FlightAnimationState::flapping,
                 "finished takeoff should return to the airborne flight state"))
    {
        return false;
    }

    if (!require(controller.update(
                     telemetry, 0.0, true,
                     bg3::simulation::FlightContactEvent::landing, false) ==
                     FlightAnimationState::landing,
                 "landing contact event should select landing animation"))
    {
        return false;
    }

    if (!require(controller.update(telemetry, 0.0, true,
                                   bg3::simulation::FlightContactEvent::none,
                                   false) == FlightAnimationState::landing,
                 "landing state should persist until its one-shot clip finishes"))
    {
        return false;
    }

    return require(controller.update(telemetry, 0.0, true,
                                     bg3::simulation::FlightContactEvent::none,
                                     true) == FlightAnimationState::idle,
                   "finished landing should return to grounded idle");
}

bool test_ground_walk_uses_speed_hysteresis()
{
    FlightAnimationStateController controller;
    AeroTelemetry telemetry{};

    if (!require(controller.update(telemetry, 0.0, true,
                                   bg3::simulation::FlightContactEvent::none,
                                   true, 0.17) == FlightAnimationState::idle,
                 "ground walk should not start below the entry threshold"))
    {
        return false;
    }

    if (!require(controller.update(telemetry, 0.0, true,
                                   bg3::simulation::FlightContactEvent::none,
                                   true, 0.19) == FlightAnimationState::walking,
                 "ground speed above the entry threshold should start walking"))
    {
        return false;
    }

    if (!require(controller.update(telemetry, 0.0, true,
                                   bg3::simulation::FlightContactEvent::none,
                                   true, 0.15) == FlightAnimationState::walking,
                 "walking should persist while speed remains above the lower exit threshold"))
    {
        return false;
    }

    if (!require(controller.update(telemetry, 0.0, true,
                                   bg3::simulation::FlightContactEvent::none,
                                   true, 0.09) == FlightAnimationState::idle,
                 "walking should stop below the lower exit threshold"))
    {
        return false;
    }

    if (!require(controller.update(telemetry, 0.0, true,
                                   bg3::simulation::FlightContactEvent::none,
                                   true, 0.15) == FlightAnimationState::idle,
                 "idle should persist until speed exceeds the higher entry threshold"))
    {
        return false;
    }

    return require(controller.update(
                        telemetry, 0.0, true,
                        bg3::simulation::FlightContactEvent::none,
                        true, std::numeric_limits<double>::quiet_NaN()) ==
                        FlightAnimationState::idle,
                    "non-finite ground speed should safely select idle");
}

bool test_state_names_are_stable()
{
    return require(
               std::string_view(bg3::simulation::flight_animation_state_name(
                   FlightAnimationState::idle)) == "IDLE",
               "idle label should be stable") &&
           require(
               std::string_view(bg3::simulation::flight_animation_state_name(
                   FlightAnimationState::flapping)) == "FLAP",
               "flap label should be stable") &&
           require(
               std::string_view(bg3::simulation::flight_animation_state_name(
                   FlightAnimationState::gliding)) == "GLIDE",
               "glide label should be stable") &&
           require(
               std::string_view(bg3::simulation::flight_animation_state_name(
                   FlightAnimationState::stalled)) == "STALL",
               "stall label should be stable") &&
           require(
               std::string_view(bg3::simulation::flight_animation_state_name(
                   FlightAnimationState::walking)) == "WALK",
               "ground-walk label should be stable") &&
           require(
               std::string_view(bg3::simulation::flight_animation_state_name(
                   FlightAnimationState::takeoff)) == "TAKEOFF",
               "takeoff label should be stable") &&
           require(
               std::string_view(bg3::simulation::flight_animation_state_name(
                   FlightAnimationState::landing)) == "LANDING",
               "landing label should be stable");
}
} // namespace

int main()
{
    if (!test_idle_and_glide_use_airspeed_hysteresis() ||
        !test_flapping_uses_smoothed_weight_with_hysteresis() ||
        !test_stall_has_priority_and_recovers() ||
        !test_ground_contact_events_drive_one_shot_states() ||
        !test_ground_walk_uses_speed_hysteresis() ||
        !test_non_finite_inputs_are_sanitized() ||
        !test_state_names_are_stable())
    {
        return 1;
    }

    std::cout << "All flight animation state tests passed.\n";
    return 0;
}

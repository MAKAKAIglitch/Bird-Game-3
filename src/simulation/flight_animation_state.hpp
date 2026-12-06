#pragma once

#include "simulation/aerodynamics.hpp"

#include <cstdint>

namespace bg3::simulation
{
enum class FlightAnimationState : std::uint8_t
{
    idle,
    flapping,
    gliding,
    stalled,
    walking,
    takeoff,
    landing
};

// Chooses a semantic animation state from aerodynamic telemetry and the
// smoothed visual wingbeat envelope and signed/absolute ground speed. Threshold
// hysteresis prevents flicker near flight and ground-locomotion boundaries.
class FlightAnimationStateController
{
public:
    [[nodiscard]] FlightAnimationState update(
        const AeroTelemetry& telemetry,
        double wingbeat_amount,
        bool grounded = false,
        FlightContactEvent contact_event = FlightContactEvent::none,
        bool one_shot_finished = true,
        double ground_speed_mps = 0.0) noexcept;

    [[nodiscard]] FlightAnimationState state() const noexcept;
    void reset() noexcept;

private:
    FlightAnimationState state_ = FlightAnimationState::idle;
};

[[nodiscard]] const char* flight_animation_state_name(
    FlightAnimationState state) noexcept;
} // namespace bg3::simulation

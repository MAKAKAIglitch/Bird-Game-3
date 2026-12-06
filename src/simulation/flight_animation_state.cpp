#include "simulation/flight_animation_state.hpp"

#include <algorithm>
#include <cmath>

namespace bg3::simulation
{
namespace
{
constexpr double kFlapEnterThreshold = 0.075;
constexpr double kFlapExitThreshold = 0.025;
constexpr double kIdleEnterAirspeedMps = 0.8;
constexpr double kIdleExitAirspeedMps = 1.6;
constexpr double kWalkEnterSpeedMps = 0.18;
constexpr double kWalkExitSpeedMps = 0.10;
} // namespace

FlightAnimationState FlightAnimationStateController::update(
    const AeroTelemetry& telemetry,
    double wingbeat_amount,
    bool grounded,
    FlightContactEvent contact_event,
    bool one_shot_finished,
    double ground_speed_mps) noexcept
{
    const double safe_wingbeat = std::isfinite(wingbeat_amount)
        ? std::clamp(wingbeat_amount, 0.0, 1.0)
        : 0.0;
    const double safe_airspeed = std::isfinite(telemetry.airspeed_mps)
        ? std::max(telemetry.airspeed_mps, 0.0)
        : 0.0;
    const double safe_ground_speed = std::isfinite(ground_speed_mps)
        ? std::abs(ground_speed_mps)
        : 0.0;

    if (contact_event == FlightContactEvent::takeoff)
    {
        state_ = FlightAnimationState::takeoff;
        return state_;
    }
    if (contact_event == FlightContactEvent::landing)
    {
        state_ = FlightAnimationState::landing;
        return state_;
    }

    if ((state_ == FlightAnimationState::takeoff ||
         state_ == FlightAnimationState::landing) &&
        !one_shot_finished)
    {
        return state_;
    }

    if (grounded)
    {
        const bool was_walking = state_ == FlightAnimationState::walking;
        const double walk_threshold = was_walking
            ? kWalkExitSpeedMps
            : kWalkEnterSpeedMps;
        state_ = safe_ground_speed > walk_threshold
            ? FlightAnimationState::walking
            : FlightAnimationState::idle;
        return state_;
    }

    if (telemetry.stalled)
    {
        state_ = FlightAnimationState::stalled;
        return state_;
    }

    const bool was_flapping = state_ == FlightAnimationState::flapping;
    const double flap_threshold = was_flapping
        ? kFlapExitThreshold
        : kFlapEnterThreshold;
    if (safe_wingbeat > flap_threshold)
    {
        state_ = FlightAnimationState::flapping;
        return state_;
    }

    const bool was_idle = state_ == FlightAnimationState::idle;
    const double idle_threshold = was_idle
        ? kIdleExitAirspeedMps
        : kIdleEnterAirspeedMps;
    state_ = safe_airspeed < idle_threshold
        ? FlightAnimationState::idle
        : FlightAnimationState::gliding;
    return state_;
}

FlightAnimationState FlightAnimationStateController::state() const noexcept
{
    return state_;
}

void FlightAnimationStateController::reset() noexcept
{
    state_ = FlightAnimationState::idle;
}

const char* flight_animation_state_name(FlightAnimationState state) noexcept
{
    switch (state)
    {
    case FlightAnimationState::idle:
        return "IDLE";
    case FlightAnimationState::flapping:
        return "FLAP";
    case FlightAnimationState::gliding:
        return "GLIDE";
    case FlightAnimationState::stalled:
        return "STALL";
    case FlightAnimationState::walking:
        return "WALK";
    case FlightAnimationState::takeoff:
        return "TAKEOFF";
    case FlightAnimationState::landing:
        return "LANDING";
    }
    return "UNKNOWN";
}
} // namespace bg3::simulation

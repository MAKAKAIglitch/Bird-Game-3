#pragma once

#include "simulation/aerodynamics.hpp"
#include "simulation/fixed_step_clock.hpp"

namespace bg3::simulation
{
class FlightSandbox
{
public:
    FlightSandbox() noexcept;

    // Controls are clamped to their physical input ranges. Non-finite input is rejected.
    bool set_controls(const FlightControl& controls) noexcept;
    [[nodiscard]] FixedStepResult advance(double frame_delta_s) noexcept;

    void reset() noexcept;

    [[nodiscard]] FlightState interpolated_state() const noexcept;
    [[nodiscard]] const FlightState& state() const noexcept;
    [[nodiscard]] const FlightControl& controls() const noexcept;
    [[nodiscard]] const AeroTelemetry& telemetry() const noexcept;
    [[nodiscard]] FlightContactEvent contact_event() const noexcept;
    [[nodiscard]] double wingbeat_phase_rad() const noexcept;
    [[nodiscard]] double interpolated_wingbeat_phase_rad() const noexcept;
    [[nodiscard]] double interpolated_wingbeat_amount() const noexcept;

private:
    static bool step_callback(void* user_data, double fixed_delta_time_s) noexcept;
    bool step(double fixed_delta_time_s) noexcept;

    FixedStepClock clock_{};
    FlightParameters parameters_{};
    FlightEnvironment environment_{};
    FlightState previous_state_{};
    FlightState current_state_{};
    FlightControl controls_{};
    AeroTelemetry telemetry_{};
    FlightContactEvent contact_event_ = FlightContactEvent::none;
    double wingbeat_phase_rad_ = 0.0;
    double previous_wingbeat_amount_ = 0.0;
    double wingbeat_amount_ = 0.0;
};
} // namespace bg3::simulation

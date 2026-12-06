#pragma once

#include <cstdint>

namespace bg3::simulation
{
struct FixedStepResult
{
    std::uint32_t steps_executed = 0;
    double interpolation_alpha = 0.0;
    double dropped_time_s = 0.0;
    bool invalid_input = false;
    bool callback_failed = false;
};

using FixedStepCallback = bool (*)(void* user_data, double fixed_delta_time_s) noexcept;

// Accumulates variable frame time and invokes a simulation callback using a
// fixed timestep. The callback is called at most max_substeps times per frame.
class FixedStepClock
{
public:
    explicit FixedStepClock(
        double fixed_delta_time_s = 1.0 / 120.0,
        std::uint32_t max_substeps = 8,
        double max_frame_delta_s = 0.25) noexcept;

    FixedStepResult advance(
        double frame_delta_s,
        FixedStepCallback callback,
        void* user_data = nullptr) noexcept;

    void reset() noexcept;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] double fixed_delta_time_s() const noexcept;
    [[nodiscard]] double accumulated_time_s() const noexcept;
    [[nodiscard]] double interpolation_alpha() const noexcept;

private:
    double fixed_delta_time_s_ = 1.0 / 120.0;
    std::uint32_t max_substeps_ = 8;
    double max_frame_delta_s_ = 0.25;
    double accumulator_s_ = 0.0;
    bool valid_ = true;
};
} // namespace bg3::simulation

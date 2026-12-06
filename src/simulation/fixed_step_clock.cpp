#include "simulation/fixed_step_clock.hpp"

#include <algorithm>
#include <cmath>

namespace bg3::simulation
{
FixedStepClock::FixedStepClock(
    double fixed_delta_time_s,
    std::uint32_t max_substeps,
    double max_frame_delta_s) noexcept
    : fixed_delta_time_s_(fixed_delta_time_s),
      max_substeps_(max_substeps),
      max_frame_delta_s_(max_frame_delta_s)
{
    valid_ = std::isfinite(fixed_delta_time_s_) &&
             fixed_delta_time_s_ > 0.0 &&
             fixed_delta_time_s_ <= 0.1 &&
             max_substeps_ > 0 &&
             std::isfinite(max_frame_delta_s_) &&
             max_frame_delta_s_ >= fixed_delta_time_s_;
}

FixedStepResult FixedStepClock::advance(
    double frame_delta_s,
    FixedStepCallback callback,
    void* user_data) noexcept
{
    FixedStepResult result{};

    if (!valid_ || !std::isfinite(frame_delta_s) || frame_delta_s < 0.0 ||
        callback == nullptr)
    {
        result.invalid_input = true;
        result.interpolation_alpha = interpolation_alpha();
        return result;
    }

    const double accepted_delta = std::min(frame_delta_s, max_frame_delta_s_);
    result.dropped_time_s += frame_delta_s - accepted_delta;
    accumulator_s_ += accepted_delta;

    while (accumulator_s_ + fixed_delta_time_s_ * 1.0e-12 >= fixed_delta_time_s_ &&
           result.steps_executed < max_substeps_)
    {
        if (!callback(user_data, fixed_delta_time_s_))
        {
            result.callback_failed = true;
            break;
        }

        accumulator_s_ -= fixed_delta_time_s_;
        if (accumulator_s_ < 0.0)
        {
            accumulator_s_ = 0.0;
        }
        ++result.steps_executed;
    }

    if (!result.callback_failed && accumulator_s_ >= fixed_delta_time_s_)
    {
        // Drop whole overdue simulation steps to avoid a spiral of death.
        // Keep the fractional remainder for smooth render interpolation.
        const double remainder = std::fmod(accumulator_s_, fixed_delta_time_s_);
        result.dropped_time_s += accumulator_s_ - remainder;
        accumulator_s_ = remainder;
    }

    result.interpolation_alpha = interpolation_alpha();
    return result;
}

void FixedStepClock::reset() noexcept
{
    accumulator_s_ = 0.0;
}

bool FixedStepClock::valid() const noexcept
{
    return valid_;
}

double FixedStepClock::fixed_delta_time_s() const noexcept
{
    return fixed_delta_time_s_;
}

double FixedStepClock::accumulated_time_s() const noexcept
{
    return accumulator_s_;
}

double FixedStepClock::interpolation_alpha() const noexcept
{
    if (!valid_ || fixed_delta_time_s_ <= 0.0)
    {
        return 0.0;
    }

    return std::clamp(accumulator_s_ / fixed_delta_time_s_, 0.0, 1.0);
}
} // namespace bg3::simulation

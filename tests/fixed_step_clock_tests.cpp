#include "simulation/fixed_step_clock.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string_view>

namespace
{
using namespace bg3::simulation;

struct Counter
{
    std::uint32_t calls = 0;
    bool should_fail = false;
    double received_step = 0.0;
};

bool count_step(void* user_data, double delta_time_s) noexcept
{
    auto* counter = static_cast<Counter*>(user_data);
    if (counter == nullptr || counter->should_fail)
    {
        return false;
    }

    ++counter->calls;
    counter->received_step = delta_time_s;
    return true;
}

int fail(std::string_view message)
{
    std::cerr << "FAIL: " << message << '\n';
    return 1;
}

bool nearly_equal(double a, double b, double tolerance = 1.0e-9)
{
    return std::abs(a - b) <= tolerance;
}

int test_two_steps_per_60hz_frame()
{
    FixedStepClock clock{};
    Counter counter{};

    const FixedStepResult result = clock.advance(1.0 / 60.0, count_step, &counter);
    if (result.invalid_input || result.callback_failed)
        return fail("60 Hz test: valid frame was rejected");
    if (result.steps_executed != 2 || counter.calls != 2)
        return fail("60 Hz test: expected two 120 Hz simulation updates");
    if (!nearly_equal(counter.received_step, 1.0 / 120.0))
        return fail("60 Hz test: callback received the wrong fixed timestep");
    if (!nearly_equal(result.interpolation_alpha, 0.0))
        return fail("60 Hz test: interpolation remainder should be zero");
    return 0;
}

int test_fractional_frame_accumulation()
{
    FixedStepClock clock{};
    Counter counter{};

    const FixedStepResult first = clock.advance(1.0 / 240.0, count_step, &counter);
    if (first.steps_executed != 0 || !nearly_equal(first.interpolation_alpha, 0.5))
        return fail("accumulation test: half-step was not retained");

    const FixedStepResult second = clock.advance(1.0 / 240.0, count_step, &counter);
    if (second.steps_executed != 1 || counter.calls != 1)
        return fail("accumulation test: two half-steps did not produce one update");
    return 0;
}

int test_catch_up_limit_and_dropped_time()
{
    FixedStepClock clock(1.0 / 120.0, 8, 0.25);
    Counter counter{};

    const FixedStepResult result = clock.advance(0.25, count_step, &counter);
    if (result.steps_executed != 8 || counter.calls != 8)
        return fail("catch-up test: max substep limit was not enforced");
    if (!(result.dropped_time_s > 0.15))
        return fail("catch-up test: excess backlog was not reported as dropped time");
    if (!(result.interpolation_alpha >= 0.0 && result.interpolation_alpha < 1.0))
        return fail("catch-up test: interpolation alpha is outside [0, 1)");
    return 0;
}

int test_frame_delta_clamping()
{
    FixedStepClock clock(1.0 / 120.0, 8, 0.05);
    Counter counter{};

    const FixedStepResult result = clock.advance(0.20, count_step, &counter);
    if (result.steps_executed != 6)
        return fail("clamp test: accepted frame time produced an unexpected step count");
    if (!nearly_equal(result.dropped_time_s, 0.15, 1.0e-8))
        return fail("clamp test: time beyond max frame delta was not reported");
    return 0;
}

int test_invalid_input_does_not_change_accumulator()
{
    FixedStepClock clock{};
    Counter counter{};

    const FixedStepResult invalid_negative = clock.advance(-0.1, count_step, &counter);
    const FixedStepResult invalid_nan = clock.advance(
        std::numeric_limits<double>::quiet_NaN(), count_step, &counter);
    const FixedStepResult invalid_callback = clock.advance(0.01, nullptr, nullptr);

    if (!invalid_negative.invalid_input || !invalid_nan.invalid_input ||
        !invalid_callback.invalid_input)
        return fail("invalid input test: bad arguments were accepted");
    if (!nearly_equal(clock.accumulated_time_s(), 0.0) || counter.calls != 0)
        return fail("invalid input test: rejected arguments changed the clock");
    return 0;
}

int test_callback_failure_preserves_pending_step()
{
    FixedStepClock clock{};
    Counter counter{};
    counter.should_fail = true;

    const FixedStepResult failed = clock.advance(1.0 / 120.0, count_step, &counter);
    if (!failed.callback_failed || failed.steps_executed != 0)
        return fail("callback failure test: callback failure was not reported");
    if (!nearly_equal(clock.accumulated_time_s(), 1.0 / 120.0))
        return fail("callback failure test: pending timestep was consumed");

    counter.should_fail = false;
    const FixedStepResult retried = clock.advance(0.0, count_step, &counter);
    if (retried.callback_failed || retried.steps_executed != 1 || counter.calls != 1)
        return fail("callback failure test: pending timestep could not be retried");
    return 0;
}

int test_reset_and_invalid_configuration()
{
    FixedStepClock clock{};
    Counter counter{};
    clock.advance(1.0 / 240.0, count_step, &counter);
    clock.reset();
    if (!nearly_equal(clock.accumulated_time_s(), 0.0) ||
        !nearly_equal(clock.interpolation_alpha(), 0.0))
        return fail("reset test: accumulator was not cleared");

    FixedStepClock invalid_clock(0.0, 8, 0.25);
    if (invalid_clock.valid())
        return fail("configuration test: zero timestep was accepted");
    const FixedStepResult result = invalid_clock.advance(1.0 / 60.0, count_step, &counter);
    if (!result.invalid_input)
        return fail("configuration test: invalid clock accepted an update");
    return 0;
}
} // namespace

int main()
{
    if (test_two_steps_per_60hz_frame() != 0 ||
        test_fractional_frame_accumulation() != 0 ||
        test_catch_up_limit_and_dropped_time() != 0 ||
        test_frame_delta_clamping() != 0 ||
        test_invalid_input_does_not_change_accumulator() != 0 ||
        test_callback_failure_preserves_pending_step() != 0 ||
        test_reset_and_invalid_configuration() != 0)
    {
        return 1;
    }

    std::cout << "All Bird Game 3 fixed-step clock tests passed.\n";
    return 0;
}

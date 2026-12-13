#include "AttemptLog.h"
#include <utility>

namespace
{
    struct TimeOfStep
    {
        RhythmTime operator()(const AttemptInput &input) const noexcept { return input.time; }
        RhythmTime operator()(const AttemptClock &clock) const noexcept { return clock.time; }
        RhythmTime operator()(const AttemptRewind &rewind) const noexcept { return rewind.target; }
        RhythmTime operator()(const AttemptRetire &retire) const noexcept { return retire.time; }
        RhythmTime operator()(const AttemptControl &control) const noexcept { return control.from; }
    };
} // namespace

RhythmTime StepTime(const AttemptStep &step) noexcept
{
    return std::visit(TimeOfStep{}, step);
}

std::size_t AttemptLog::Add(AttemptStep step)
{
    steps_.push_back(std::move(step));
    return steps_.size() - 1;
}

std::vector<AttemptInput> AttemptLog::Inputs() const
{
    std::vector<AttemptInput> inputs;
    for (const auto &step : steps_)
        if (const auto *input = std::get_if<AttemptInput>(&step))
            inputs.push_back(*input);
    return inputs;
}

std::vector<PlayControlEvent> AttemptLog::Controls() const
{
    std::vector<PlayControlEvent> controls;
    std::size_t inputs = 0;
    for (const auto &step : steps_)
    {
        if (std::holds_alternative<AttemptInput>(step))
            ++inputs;
        else if (const auto *control = std::get_if<AttemptControl>(&step))
            controls.push_back({control->type, control->from, control->to, inputs, control->pauseMenuShown});
    }
    return controls;
}

#include "AttemptLog.h"
#include <utility>

namespace
{
    struct TimeOfStep
    {
        RhythmTime operator()(const AttemptInput &input) const noexcept { return input.time; }
        RhythmTime operator()(const AttemptClock &clock) const noexcept { return clock.time; }
        RhythmTime operator()(const AttemptPause &pause) const noexcept { return pause.time; }
        RhythmTime operator()(const AttemptResume &resume) const noexcept { return resume.from; }
        RhythmTime operator()(const AttemptSkip &skip) const noexcept { return skip.from; }
        RhythmTime operator()(const AttemptRewind &rewind) const noexcept { return rewind.from; }
        RhythmTime operator()(const AttemptRetire &retire) const noexcept { return retire.time; }
    };

    // The marker of a control step, without the inputs before it; none for an input or a clock step.
    struct MarkerOfStep
    {
        using Marker = std::optional<PlayControlEvent>;
        Marker operator()(const AttemptInput &) const noexcept { return std::nullopt; }
        Marker operator()(const AttemptClock &) const noexcept { return std::nullopt; }
        Marker operator()(const AttemptPause &pause) const noexcept
        {
            return PlayControlEvent{PlayControlType::Pause, pause.time, pause.time, 0, pause.menuShown};
        }
        Marker operator()(const AttemptResume &resume) const noexcept
        {
            return PlayControlEvent{PlayControlType::Resume, resume.from, resume.to};
        }
        Marker operator()(const AttemptSkip &skip) const noexcept
        {
            return PlayControlEvent{PlayControlType::Skip, skip.from, skip.to};
        }
        Marker operator()(const AttemptRewind &rewind) const noexcept
        {
            return PlayControlEvent{PlayControlType::Rewind, rewind.from, rewind.to};
        }
        Marker operator()(const AttemptRetire &retire) const noexcept
        {
            return PlayControlEvent{PlayControlType::Retire, retire.time, retire.time};
        }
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
        else if (auto marker = std::visit(MarkerOfStep{}, step))
        {
            marker->inputIndex = inputs;
            controls.push_back(*marker);
        }
    }
    return controls;
}

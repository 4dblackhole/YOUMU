#include "Mode/Submodules/AutomationPlayback.h"
#include "Automation/EffectValidation.h"
#include "Mode/Submodules/PlaySession.h"
#include "Utf8/Utf8.h"

#include <algorithm>
#include <iterator>

AutomationPlayback::AutomationPlayback(const PlaySession &session) noexcept : session_(session)
{
}

bool AutomationPlayback::Current() const noexcept
{
    return revision_ == session_.get().AutomationRevision();
}

void AutomationPlayback::Follow()
{
    if (Current())
        return;
    revision_ = session_.get().AutomationRevision();
    time_.reset();
    values_.clear();
    lastValues_.assign(session_.get().EffectTracks().size(), std::nullopt);
    fault_.reset();
}

const std::vector<AutomationValue> &AutomationPlayback::Evaluate(const RhythmTime time)
{
    Follow();
    if (time_ == time)
        return values_;
    time_.reset();
    const auto &effects = session_.get().Effects();
    auto &selected = indices_;
    selected.clear();
    std::size_t trackIndex = 0;
    for (const auto &[key, indices] : session_.get().EffectTracks())
    {
        const auto next = std::ranges::upper_bound(indices, time, {},
            [&effects](std::size_t i) { return effects[i].timing; });
        if (next != indices.begin())
            selected.emplace_back(*std::prev(next), trackIndex);
        ++trackIndex;
    }
    // Preserve authored order across targets that share the same output bus.
    std::ranges::sort(selected, {}, [](const auto &entry) { return entry.first; });
    values_.resize(selected.size());
    for (std::size_t i = 0; i < selected.size(); ++i)
    {
        const auto &[effectIndex, track] = selected[i];
        const auto &command = effects[effectIndex];
        auto &value = values_[i];
        value.type = command.command.Type();
        value.target = EffectTarget(command.command);
        value.value = EvaluateTrack(effectIndex, track, time);
    }
    time_ = time;
    return values_;
}

bool AutomationPlayback::IsHighlightActive(const RhythmTime time)
{
    for (const auto &value : Evaluate(time))
        if (value.type == EffectCommandType::Highlight) return value.value >= .5;
    return false;
}

std::string_view AutomationPlayback::Error() const noexcept
{
    return Current() && fault_ ? std::string_view{fault_->text} : std::string_view{};
}

std::string_view AutomationPlayback::ErrorLocation() const noexcept
{
    const auto error = Error();
    return error.substr(0, error.empty() ? 0 : fault_->locationLength);
}

std::string_view AutomationPlayback::ErrorCause() const noexcept
{
    const auto error = Error();
    const auto rest = error.substr(error.empty() ? 0 : fault_->locationLength);
    return rest.starts_with(' ') ? rest.substr(1) : rest;
}

double AutomationPlayback::EvaluateTrack(const std::size_t effectIndex, const std::size_t trackIndex,
                                         const RhythmTime time)
{
    const auto &effect = session_.get().Effects()[effectIndex];
    auto &lastValue = lastValues_[trackIndex];
    // The validated From value anchors a track until its first successful
    // sample, including a first query that seeks directly into a failure.
    if (!lastValue)
        lastValue = effect.command.beginValue;
    // A failed sample is expected while playing (load-time validation samples only 129 points), so it is a value:
    // the track keeps its last good value and the playback remembers the first failure.
    const auto sample = Interpolate(effect, time);
    if (const auto *fault = std::get_if<InterpolationFault>(&sample))
    {
        RecordError(effect, InterpolationFaultMessage(*fault));
        return *lastValue;
    }
    const double value = std::get<double>(sample);
    if (const auto error = CheckEffectValue(effect.command.Type(), value))
    {
        RecordError(effect, error->message);
        return *lastValue;
    }
    lastValue = value;
    return value;
}

void AutomationPlayback::RecordError(const CompiledEffectCommand &effect, const std::string_view cause)
{
    if (fault_)
        return;
    std::string text = utf8::GenericPathToUtf8Lossy(effect.command.source.file) + ":" +
                       std::to_string(effect.command.source.line);
    const std::size_t locationLength = text.size();
    text += " [" + std::string(EffectTarget(effect.command)) + "] ";
    text += cause;
    fault_ = Fault{std::move(text), locationLength};
}

InterpolationResult AutomationPlayback::Interpolate(const CompiledEffectCommand &command, const RhythmTime time) noexcept
{
    if (command.duration <= RhythmDuration::zero()) return command.command.endValue;
    return TryEvaluateInterpolation(command.command,
        static_cast<double>((time - command.timing).count()) / static_cast<double>(command.duration.count()));
}

#include "Automation/TimedEffects.h"
#include "Automation/InterpolationExpression.h"
#include <cmath>
#include <iterator>
#include <string>

TimedEffects::TimedEffects(std::vector<CompiledEffectCommand> commands, const bool ignoreSpeed)
    : commands_(std::move(commands))
{
    if (ignoreSpeed)
        std::erase_if(commands_, [](const auto &effect) { return IsSpeedEffect(effect.command.Type()); });
    for (const auto &command : commands_)
        index_.insert_or_assign({command.command.Type(), command.timing}, &command);
}

const CompiledEffectCommand *TimedEffects::Find(const EffectCommandType type, const RhythmTime time) const
{
    const auto next = index_.upper_bound({type, time});
    if (next == index_.begin())
        return nullptr;
    const auto previous = std::prev(next);
    return previous->first.first == type ? previous->second : nullptr;
}

std::variant<double, Diagnostic> TimedEffects::NoteSpeed(const RhythmTime time, const SourceLocation &where,
                                                         const std::string_view what) const
{
    double speed = 1;
    const auto *const selected = Find(EffectCommandType::NoteSpeed, time);
    if (selected != nullptr && selected->duration <= RhythmDuration::zero())
        speed = selected->command.endValue;
    else if (selected != nullptr)
    {
        const auto sample = TryEvaluateInterpolation(
            selected->command, static_cast<double>(static_cast<long double>(time.count()) - selected->timing.count()) /
                                   static_cast<double>(selected->duration.count()));
        if (const auto *fault = std::get_if<InterpolationFault>(&sample))
            return Diagnostic{DiagnosticSeverity::Error, selected->command.source,
                              std::string(InterpolationFaultMessage(*fault))};
        speed = std::get<double>(sample);
    }
    if (!std::isfinite(speed) || speed <= 0)
        return Diagnostic{DiagnosticSeverity::Error, where, std::string(what) + " must be positive and finite."};
    return speed;
}

std::vector<CompiledEffectCommand> TimedEffects::TakeCommands() &&
{
    index_.clear();
    return std::move(commands_);
}

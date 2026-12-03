#include "Automation/AutomationFallback.h"
#include "Automation/EffectValidation.h"

double AutomationFallback::Resolve(const EffectCommand &command, const InterpolationResult &sample)
{
    const auto *fault = std::get_if<InterpolationFault>(&sample);
    const auto error = fault ? std::optional<EditError>{EditError{std::string(InterpolationFaultMessage(*fault))}}
                             : CheckEffectValue(command.Type(), std::get<double>(sample));
    if (!error)
    {
        const double value = std::get<double>(sample);
        lastValues_.insert_or_assign(&command, value);
        return value;
    }
    Record(command, error->message);
    const auto last = lastValues_.find(&command);
    return last != lastValues_.end() ? last->second : command.beginValue;
}

void AutomationFallback::Clear() noexcept
{
    lastValues_.clear();
    error_.clear();
}

void AutomationFallback::Record(const EffectCommand &command, const std::string_view cause)
{
    if (!error_.empty())
        return;
    const auto path = command.source.file.generic_u8string();
    error_ = std::string(reinterpret_cast<const char *>(path.data()), path.size()) + ":" +
             std::to_string(command.source.line) + " [" + std::string(EffectTarget(command)) + "] ";
    error_ += cause;
}

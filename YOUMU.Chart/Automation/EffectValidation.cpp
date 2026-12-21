#include "Automation/EffectValidation.h"
#include "Automation/AutomationCurves.h"
#include "Automation/EffectCommandKinds.h"
#include "Automation/InterpolationExpression.h"
#include "Timing/MusicalTimeline.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
    // An Area is checked at u = k/128, k = 0..128.
    constexpr int CurveSampleSteps = 128;
} // namespace

std::optional<EditError> CheckEffectValue(EffectCommandType type, double value)
{
    if (!std::isfinite(value))
        return EditError{"Effect value must be finite."};
    return EffectCommandKindFor(type).CheckValue(value);
}

std::optional<EditError> CheckEffectCommand(const EffectCommand &command)
{
    if (auto error = CheckEffectValue(command.Type(), command.beginValue))
        return error;
    if (auto error = CheckEffectValue(command.Type(), command.endValue))
        return error;
    if (!std::isfinite(command.durationMilliseconds) || command.durationMilliseconds < 0)
        return EditError{"Effect duration must be finite and non-negative."};
    if (command.durationMilliseconds * 1000 >=
        static_cast<double>(std::numeric_limits<RhythmDuration::rep>::max()))
        return EditError{"Effect duration exceeds the microsecond clock range."};
    if (auto error = EffectCommandKindFor(command.Type()).CheckTarget(command))
        return error;
    if (command.endPosition && *command.endPosition <= command.position)
        return EditError{"Area end must follow its start."};
    const bool nonPositiveEndpoint = command.beginValue <= 0 || command.endValue <= 0;
    if (command.endPosition && CurveFor(command.curve).RequiresPositiveEndpoints() && nonPositiveEndpoint)
        return EditError{"Exponential/Harmonic endpoints must be positive."};
    if (command.endPosition)
    {
        // Sampling catches common authoring errors; runtime evaluation must
        // still guard unsampled singularities in user expressions.
        for (int i = 0; i <= CurveSampleSteps; ++i)
        {
            const auto sample = TryEvaluateInterpolation(command, static_cast<double>(i) / CurveSampleSteps);
            if (const auto *fault = std::get_if<InterpolationFault>(&sample))
                return EditError{std::string(InterpolationFaultMessage(*fault))};
            if (auto error = CheckEffectValue(command.Type(), std::get<double>(sample)))
                return error;
        }
    }
    return std::nullopt;
}

double SmallestCheckedValue(const EffectCommand &command)
{
    double smallest = std::min(command.beginValue, command.endValue);
    if (!command.endPosition)
        return smallest;
    for (int i = 0; i <= CurveSampleSteps; ++i)
    {
        const auto sample = TryEvaluateInterpolation(command, static_cast<double>(i) / CurveSampleSteps);
        if (const auto *value = std::get_if<double>(&sample))
            smallest = std::min(smallest, *value);
    }
    return smallest;
}

std::optional<EditError> TryResolveEffectInterpolations(EffectDocument &document)
{
    CompiledInterpolations compiled;
    for (const auto &[name, expression] : document.interpolations)
    {
        auto parsed = InterpolationExpression::Parse(expression);
        if (const auto *issue = std::get_if<InterpolationSyntaxIssue>(&parsed))
            return EditError{issue->message};
        compiled.emplace(name, std::make_shared<const InterpolationExpression>(
                                   std::move(std::get<InterpolationExpression>(parsed))));
    }
    for (auto &command : document.commands)
    {
        if (!command.endPosition)
            continue;
        if (auto error = TryResolveInterpolation(command, compiled))
            return error;
    }
    return std::nullopt;
}

std::optional<EditError> CheckEffectDocument(const EffectDocument &document)
{
    for (const auto &command : document.commands)
        if (auto error = CheckEffectCommand(command))
            return error;
    for (const auto &change : document.hitSoundChanges)
    {
        if (!document.hitSounds.contains(change.soundIndex) || (change.keyType != 1 && change.keyType != 2))
            return EditError{"Invalid hit sound change index or key ID."};
    }
    return std::nullopt;
}

std::optional<EditError> CheckEffectPositions(const EffectDocument &document, const MusicalTimeline &timeline)
{
    const auto valid = [&timeline](MusicalPosition p)
    {
        return p.measure >= 0 && p.measure < MaximumMeasureCount && p.fraction >= Rational{} &&
               p.fraction < timeline.MeasureLength(p.measure);
    };
    for (const auto &command : document.commands)
    {
        if (!valid(command.position) || (command.endPosition && !valid(*command.endPosition)))
            return EditError{"Effect starts or ends outside its measure."};
    }
    for (const auto &change : document.hitSoundChanges)
    {
        if (!valid(change.position))
            return EditError{"Hit sound change starts outside its measure."};
    }
    // Each position is compiled on its own, so each must compute exactly with the pattern's fractions.
    for (const auto &command : document.commands)
    {
        if (auto error = timeline.CheckPosition(command.position))
            return error;
        if (auto error = command.endPosition ? timeline.CheckPosition(*command.endPosition) : std::nullopt)
            return error;
    }
    for (const auto &change : document.hitSoundChanges)
        if (auto error = timeline.CheckPosition(change.position))
            return error;
    return std::nullopt;
}

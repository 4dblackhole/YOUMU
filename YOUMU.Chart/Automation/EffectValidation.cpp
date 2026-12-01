#include "Automation/EffectValidation.h"
#include "Automation/AutomationCurves.h"
#include "Automation/EffectCommandKinds.h"
#include "Automation/InterpolationExpression.h"
#include "Timing/MusicalTimeline.h"
#include <cmath>
#include <limits>
#include <stdexcept>

namespace
{
    void ThrowIf(const std::optional<EditError> &error)
    {
        if (error)
            throw std::invalid_argument(error->message);
    }
} // namespace

std::optional<EditError> CheckEffectValue(EffectCommandType type, double value)
{
    if (!std::isfinite(value))
        return EditError{"Effect value must be finite."};
    return EffectCommandKindFor(type).CheckValue(value);
}

std::optional<EditError> CheckEffectCommand(const EffectCommand &command)
{
    if (auto error = CheckEffectValue(command.type, command.beginValue))
        return error;
    if (auto error = CheckEffectValue(command.type, command.endValue))
        return error;
    if (!std::isfinite(command.durationMilliseconds) || command.durationMilliseconds < 0)
        return EditError{"Effect duration must be finite and non-negative."};
    if (command.durationMilliseconds * 1000 >=
        static_cast<double>(std::numeric_limits<RhythmDuration::rep>::max()))
        return EditError{"Effect duration exceeds the microsecond clock range."};
    if (auto error = EffectCommandKindFor(command.type).CheckTarget(command))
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
        for (int i = 0; i <= 128; ++i)
        {
            const auto sample = TryEvaluateInterpolation(command, i / 128.0);
            if (const auto *fault = std::get_if<InterpolationFault>(&sample))
                return EditError{std::string(InterpolationFaultMessage(*fault))};
            if (auto error = CheckEffectValue(command.type, std::get<double>(sample)))
                return error;
        }
    }
    return std::nullopt;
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
        if (!command.endPosition || command.curveName.empty())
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
    return std::nullopt;
}

void ValidateEffectValue(EffectCommandType type, double value)
{
    ThrowIf(CheckEffectValue(type, value));
}

void ValidateEffectCommand(const EffectCommand &command)
{
    ThrowIf(CheckEffectCommand(command));
}

void ResolveEffectInterpolations(EffectDocument &document)
{
    ThrowIf(TryResolveEffectInterpolations(document));
}

void ValidateEffectDocument(const EffectDocument &document)
{
    ThrowIf(CheckEffectDocument(document));
}

void ValidateEffectPositions(const EffectDocument &document, const MusicalTimeline &timeline)
{
    ThrowIf(CheckEffectPositions(document, timeline));
}

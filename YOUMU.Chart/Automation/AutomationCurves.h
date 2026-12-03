#pragma once
#include "Automation/InterpolationExpression.h"
#include "Model/Submodules/EffectDocument.h"
#include <optional>
#include <string>
#include <string_view>

// What one AutomationCurve kind does with an Area: its formula, its endpoint rule and its YME name.
// AutomationCurve stays the tag a command stores (editor forms and tests set it); the behaviour lives here.
class IAutomationCurve
{
  public:
    virtual ~IAutomationCurve() = default;
    // progress is already clamped to [0,1]. Only an expression curve can fault (InterpolationExpression.h).
    [[nodiscard]] virtual InterpolationResult Evaluate(const EffectCommand &command, double progress) const noexcept = 0;
    // A curve that takes powers of or divides by its endpoints needs both of them positive.
    [[nodiscard]] virtual bool RequiresPositiveEndpoints() const noexcept
    {
        return false;
    }
    // The built-in Curve= name, or empty when a file cannot name the kind with one.
    [[nodiscard]] virtual std::string_view Name() const noexcept
    {
        return {};
    }
};

// The static curve object for a tag. A tag outside the enum keeps linear values and has no name.
[[nodiscard]] const IAutomationCurve &CurveFor(const CommandCurve &curve) noexcept;
// The name a YME gives a curve in Curve=; empty when it has none.
[[nodiscard]] std::string_view CurveName(const CommandCurve &curve) noexcept;
// The curve a Curve= name selects: a built-in one, otherwise one still to be resolved.
[[nodiscard]] CommandCurve CurveNamed(std::string name);
// The built-in curve a YME Curve= name selects, or nullopt for a name an [Interpolation] entry may define.
[[nodiscard]] std::optional<AutomationCurve> BuiltInCurveNamed(std::string_view name) noexcept;

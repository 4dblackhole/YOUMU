#include "Automation/AutomationCurves.h"
#include "Automation/InterpolationExpression.h"
#include <array>
#include <cmath>

namespace
{
    class StepCurve final : public IAutomationCurve
    {
      public:
        [[nodiscard]] InterpolationResult Evaluate(const EffectCommand &c, double u) const noexcept override
        {
            return u >= 1 ? c.endValue : c.beginValue;
        }
    };

    class LinearCurve final : public IAutomationCurve
    {
      public:
        [[nodiscard]] InterpolationResult Evaluate(const EffectCommand &c, double u) const noexcept override
        {
            return std::lerp(c.beginValue, c.endValue, u);
        }
        [[nodiscard]] std::string_view Name() const noexcept override
        {
            return "Linear";
        }
    };

    // Not nameable in a YME, so an [Interpolation] entry may still use the name "Smoothstep".
    class SmoothstepCurve final : public IAutomationCurve
    {
      public:
        [[nodiscard]] InterpolationResult Evaluate(const EffectCommand &c, double u) const noexcept override
        {
            return std::lerp(c.beginValue, c.endValue, u * u * (3 - 2 * u));
        }
    };

    class ExponentialCurve final : public IAutomationCurve
    {
      public:
        [[nodiscard]] InterpolationResult Evaluate(const EffectCommand &c, double u) const noexcept override
        {
            return std::pow(c.beginValue, 1 - u) * std::pow(c.endValue, u);
        }
        [[nodiscard]] bool RequiresPositiveEndpoints() const noexcept override
        {
            return true;
        }
        [[nodiscard]] std::string_view Name() const noexcept override
        {
            return "Exponential";
        }
    };

    class HarmonicCurve final : public IAutomationCurve
    {
      public:
        [[nodiscard]] InterpolationResult Evaluate(const EffectCommand &c, double u) const noexcept override
        {
            return c.beginValue * c.endValue / ((1 - u) * c.endValue + u * c.beginValue);
        }
        [[nodiscard]] bool RequiresPositiveEndpoints() const noexcept override
        {
            return true;
        }
        [[nodiscard]] std::string_view Name() const noexcept override
        {
            return "Harmonic";
        }
    };

    // Runs the command's compiled [Interpolation] entry; its YME name is the command's curveName.
    class ExpressionCurve final : public IAutomationCurve
    {
      public:
        [[nodiscard]] InterpolationResult Evaluate(const EffectCommand &c, double u) const noexcept override
        {
            if (!c.interpolation)
                return InterpolationFault::Unresolved;
            return c.interpolation->TryEvaluate(u, c.beginValue, c.endValue);
        }
    };

    // An out-of-range tag evaluated linearly before the curves had objects; it keeps that and stays unnamed.
    class UnknownCurve final : public IAutomationCurve
    {
      public:
        [[nodiscard]] InterpolationResult Evaluate(const EffectCommand &c, double u) const noexcept override
        {
            return std::lerp(c.beginValue, c.endValue, u);
        }
    };

    const StepCurve step{};
    const LinearCurve linear{};
    const SmoothstepCurve smoothstep{};
    const ExponentialCurve exponential{};
    const HarmonicCurve harmonic{};
    const ExpressionCurve expression{};
    const UnknownCurve unknown{};

    // Indexed by AutomationCurve; the asserts keep the order tied to the enum.
    const std::array<const IAutomationCurve *, 6> curves{&step,        &linear,   &smoothstep,
                                                         &exponential, &harmonic, &expression};
    static_assert(static_cast<std::size_t>(AutomationCurve::Step) == 0);
    static_assert(static_cast<std::size_t>(AutomationCurve::Linear) == 1);
    static_assert(static_cast<std::size_t>(AutomationCurve::Smoothstep) == 2);
    static_assert(static_cast<std::size_t>(AutomationCurve::Exponential) == 3);
    static_assert(static_cast<std::size_t>(AutomationCurve::Harmonic) == 4);
    static_assert(static_cast<std::size_t>(AutomationCurve::Expression) == 5);
} // namespace

const IAutomationCurve &CurveFor(AutomationCurve curve) noexcept
{
    const auto index = static_cast<std::size_t>(curve);
    return index < curves.size() ? *curves[index] : unknown;
}

std::optional<AutomationCurve> BuiltInCurveNamed(std::string_view name) noexcept
{
    for (std::size_t i = 0; i < curves.size(); ++i)
    {
        const auto curveName = curves[i]->Name();
        if (!curveName.empty() && curveName == name)
            return static_cast<AutomationCurve>(i);
    }
    return std::nullopt;
}

#include "Automation/InterpolationExpression.h"
#include "Automation/AutomationCurves.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <utility>

std::string_view InterpolationFaultMessage(InterpolationFault fault) noexcept
{
switch (fault)
{
case InterpolationFault::BezierControlX:
    return "Bezier control point X must be in [0,1].";
case InterpolationFault::Unresolved:
    return "Unresolved interpolation function.";
case InterpolationFault::NonFinite:
default:
    return "Interpolation result must be finite.";
}
}
namespace
{
[[noreturn]] void ThrowFault(InterpolationFault fault)
{
throw std::invalid_argument(std::string(InterpolationFaultMessage(fault)));
}
double ValueOrThrow(const InterpolationResult &result)
{
if (const auto *fault = std::get_if<InterpolationFault>(&result))
    ThrowFault(*fault);
return std::get<double>(result);
}
} // namespace
void ResolveInterpolation(EffectCommand &command, const CompiledInterpolations &expressions)
{
if (const auto error = TryResolveInterpolation(command, expressions))
    throw std::invalid_argument(error->message);
}
std::optional<EditError> TryResolveInterpolation(EffectCommand &command, const CompiledInterpolations &expressions)
{
command.interpolation.reset();
if (const auto builtIn = BuiltInCurveNamed(command.curveName))
{
    command.curve = *builtIn;
    return std::nullopt;
}
const auto definition = expressions.find(command.curveName);
if (definition == expressions.end())
    return EditError{"Undefined interpolation function."};
command.curve = AutomationCurve::Expression;
command.interpolation = definition->second;
return std::nullopt;
}
namespace
{
double Cubic(double t, double a, double b)
{
const double v = 1 - t;
return 3 * v * v * t * a + 3 * v * t * t * b + t * t * t;
}
[[nodiscard]] bool IsOutsideUnitInterval(double value)
{
return value < 0 || value > 1;
}
// The eased value, or nullopt when a control point's X leaves [0,1].
std::optional<double> Bezier(double u, double x1, double y1, double x2, double y2) noexcept
{
if (IsOutsideUnitInterval(x1) || IsOutsideUnitInterval(x2))
    return std::nullopt;
if (u <= 0 || u >= 1)
    return u;
double low = 0, high = 1;
for (int i = 0; i < 48; ++i)
{
    const double middle = (low + high) * .5;
    if (Cubic(middle, x1, x2) < u)
        low = middle;
    else
        high = middle;
}
return Cubic((low + high) * .5, y1, y2);
}
} // namespace
InterpolationExpression::InterpolationExpression(std::string_view expression) : source_(expression)
{
if (const auto issue = Compile())
    throw InterpolationSyntaxError(issue->message, issue->position);
}
std::variant<InterpolationExpression, InterpolationSyntaxIssue> InterpolationExpression::Parse(std::string_view expression)
{
InterpolationExpression parsed(Unparsed{}, expression);
if (auto issue = parsed.Compile())
    return std::move(*issue);
return std::move(parsed);
}
std::optional<InterpolationSyntaxIssue> InterpolationExpression::Compile()
{
if (source_.empty() || source_.size() > 4096)
    return InterpolationSyntaxIssue{"Interpolation expression is empty or too long.", 0};
// Parse errors report where the parser stopped, so an editor can point at it.
Sum();
if (!Failed())
    Take(' ');
if (!Failed() && cursor_ != source_.size())
    Fail("Unexpected interpolation token.");
return std::exchange(issue_, std::nullopt);
}
void InterpolationExpression::Fail(std::string message)
{
// The first issue stands; the parse unwinds without moving it.
if (!issue_)
    issue_ = InterpolationSyntaxIssue{std::move(message), cursor_};
}
bool InterpolationExpression::Take(char character)
{
while (cursor_ < source_.size() && std::isspace(static_cast<unsigned char>(source_[cursor_])))
    ++cursor_;
if (cursor_ == source_.size() || source_[cursor_] != character)
    return false;
++cursor_;
return true;
}
void InterpolationExpression::Emit(Op op, double value)
{
if (code_.size() >= 256)
{
    Fail("Interpolation expression is too complex.");
    return;
}
code_.push_back({op, value});
}
void InterpolationExpression::Sum()
{
Product();
while (!Failed())
{
    if (Take('+'))
    {
        Product();
        if (!Failed())
            Emit(Op::Add);
    }
    else if (Take('-'))
    {
        Product();
        if (!Failed())
            Emit(Op::Subtract);
    }
    else
        break;
}
}
void InterpolationExpression::Product()
{
Unary();
while (!Failed())
{
    if (Take('*'))
    {
        Unary();
        if (!Failed())
            Emit(Op::Multiply);
    }
    else if (Take('/'))
    {
        Unary();
        if (!Failed())
            Emit(Op::Divide);
    }
    else
        break;
}
}
void InterpolationExpression::Unary()
{
if (++depth_ > 64)
{
    Fail("Interpolation nesting is too deep.");
    return;
}
if (Take('-'))
{
    Unary();
    if (!Failed())
        Emit(Op::Negate);
}
else if (Take('+'))
    Unary();
else
    Power();
--depth_;
}
void InterpolationExpression::Power()
{
Primary();
if (Failed())
    return;
if (Take('^'))
{
    Unary();
    if (!Failed())
        Emit(Op::Power);
}
}
void InterpolationExpression::Primary()
{
if (Take('('))
{
    Sum();
    if (!Failed() && !Take(')'))
        Fail("Missing interpolation closing parenthesis.");
    return;
}
if (cursor_ < source_.size() &&
    (std::isdigit(static_cast<unsigned char>(source_[cursor_])) || source_[cursor_] == '.'))
{
    char *end{};
    const double value = std::strtod(source_.c_str() + cursor_, &end);
    if (end == source_.c_str() + cursor_ || !std::isfinite(value))
    {
        Fail("Invalid interpolation number.");
        return;
    }
    cursor_ = static_cast<std::size_t>(end - source_.c_str());
    Emit(Op::Number, value);
    return;
}
const auto begin = cursor_;
while (cursor_ < source_.size() &&
       (std::isalnum(static_cast<unsigned char>(source_[cursor_])) || source_[cursor_] == '_'))
    ++cursor_;
const auto name = source_.substr(begin, cursor_ - begin);
if (name == "u")
    Emit(Op::Progress);
else if (name == "From")
    Emit(Op::From);
else if (name == "To")
    Emit(Op::To);
else if (name == "Bezier" && Take('('))
{
    for (int i = 0; i < 5; ++i)
    {
        if (i && !Take(','))
        {
            Fail("Bezier requires five arguments.");
            return;
        }
        Sum();
        if (Failed())
            return;
    }
    if (!Take(')'))
    {
        Fail("Bezier requires five arguments.");
        return;
    }
    Emit(Op::Bezier);
}
else
    Fail("Unknown interpolation variable/function: " + name);
}
double InterpolationExpression::Evaluate(double progress, double from, double to) const
{
return ValueOrThrow(TryEvaluate(progress, from, to));
}
InterpolationResult InterpolationExpression::TryEvaluate(double progress, double from, double to) const noexcept
{
std::array<double, 256> stack{};
std::size_t count{};
for (const auto instruction : code_)
{
    switch (instruction.op)
    {
    case Op::Number:
        stack[count++] = instruction.number;
        break;
    case Op::Progress:
        stack[count++] = progress;
        break;
    case Op::From:
        stack[count++] = from;
        break;
    case Op::To:
        stack[count++] = to;
        break;
    case Op::Negate:
        stack[count - 1] = -stack[count - 1];
        break;
    case Op::Bezier:
    {
        count -= 4;
        const auto eased =
            Bezier(stack[count - 1], stack[count], stack[count + 1], stack[count + 2], stack[count + 3]);
        if (!eased)
            return InterpolationFault::BezierControlX;
        stack[count - 1] = *eased;
        break;
    }
    default:
        const double right = stack[--count];
        double &left = stack[count - 1];
        switch (instruction.op)
        {
        case Op::Add:
            left += right;
            break;
        case Op::Subtract:
            left -= right;
            break;
        case Op::Multiply:
            left *= right;
            break;
        case Op::Divide:
            left /= right;
            break;
        case Op::Power:
            left = std::pow(left, right);
            break;
        default:
            break;
        }
    }
    if (!count || !std::isfinite(stack[count - 1]))
        return InterpolationFault::NonFinite;
}
return stack[0];
}
double EvaluateInterpolation(const EffectCommand &command, double progress)
{
return ValueOrThrow(TryEvaluateInterpolation(command, progress));
}
InterpolationResult TryEvaluateInterpolation(const EffectCommand &command, double progress) noexcept
{
return CurveFor(command.curve).Evaluate(command, std::clamp(progress, 0.0, 1.0));
}

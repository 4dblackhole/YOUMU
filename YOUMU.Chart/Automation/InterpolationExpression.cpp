#include "Automation/InterpolationExpression.h"
#include "Automation/AutomationCurves.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <utility>

std::string_view InterpolationFaultMessage(InterpolationFault fault) noexcept
{
// In InterpolationFault's order; a value outside the enum reads as NonFinite.
constexpr std::array<std::string_view, 3> messages{"Interpolation result must be finite.",
                                                   "Bezier control point X must be in [0,1].",
                                                   "Unresolved interpolation function."};
const auto index = static_cast<std::size_t>(fault);
return index < messages.size() ? messages[index] : messages.front();
}
std::optional<EditError> TryResolveInterpolation(EffectCommand &command, const CompiledInterpolations &expressions)
{
auto *const named = std::get_if<NamedCurve>(&command.curve);
if (named == nullptr)
    return std::nullopt;
named->expression.reset();
const auto definition = expressions.find(named->name);
if (definition == expressions.end())
    return EditError{"Undefined interpolation function."};
named->expression = definition->second;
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
// A compiled expression never needs more slots than it has instructions, which Emit caps at the stack size.
struct InterpolationExpression::Machine
{
    static constexpr std::size_t Capacity = 256;
    std::array<double, Capacity> stack{};
    std::size_t count{};
    double progress{}, from{}, to{};

    void Push(double value) noexcept
    {
        stack[count++] = value;
    }
    [[nodiscard]] double &Top() noexcept
    {
        return stack[count - 1];
    }
    // Replaces the top two values with operation(below, top).
    template <class Operation> void Combine(Operation operation) noexcept
    {
        const double right = stack[--count];
        Top() = operation(Top(), right);
    }
};
namespace
{
using Fault = std::optional<InterpolationFault>;
} // namespace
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
void InterpolationExpression::Emit(Step step, double value)
{
if (code_.size() >= Machine::Capacity)
{
    Fail("Interpolation expression is too complex.");
    return;
}
code_.push_back({step, value});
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
            Emit([](Machine &m, double) noexcept { m.Combine(std::plus<>{}); return Fault{}; });
    }
    else if (Take('-'))
    {
        Product();
        if (!Failed())
            Emit([](Machine &m, double) noexcept { m.Combine(std::minus<>{}); return Fault{}; });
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
            Emit([](Machine &m, double) noexcept { m.Combine(std::multiplies<>{}); return Fault{}; });
    }
    else if (Take('/'))
    {
        Unary();
        if (!Failed())
            Emit([](Machine &m, double) noexcept { m.Combine(std::divides<>{}); return Fault{}; });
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
        Emit([](Machine &m, double) noexcept { m.Top() = -m.Top(); return Fault{}; });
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
        Emit([](Machine &m, double) noexcept {
            m.Combine([](double base, double exponent) { return std::pow(base, exponent); });
            return Fault{};
        });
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
    Emit([](Machine &m, double number) noexcept { m.Push(number); return Fault{}; }, value);
    return;
}
const auto begin = cursor_;
while (cursor_ < source_.size() &&
       (std::isalnum(static_cast<unsigned char>(source_[cursor_])) || source_[cursor_] == '_'))
    ++cursor_;
const auto name = source_.substr(begin, cursor_ - begin);
if (name == "u")
    Emit([](Machine &m, double) noexcept { m.Push(m.progress); return Fault{}; });
else if (name == "From")
    Emit([](Machine &m, double) noexcept { m.Push(m.from); return Fault{}; });
else if (name == "To")
    Emit([](Machine &m, double) noexcept { m.Push(m.to); return Fault{}; });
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
    // Bezier(u, x1, y1, x2, y2): the four control values sit above u on the stack.
    Emit([](Machine &m, double) noexcept -> Fault {
        m.count -= 4;
        const double *control = &m.stack[m.count];
        const auto eased = Bezier(m.Top(), control[0], control[1], control[2], control[3]);
        if (!eased)
            return InterpolationFault::BezierControlX;
        m.Top() = *eased;
        return std::nullopt;
    });
}
else
    Fail("Unknown interpolation variable/function: " + name);
}
InterpolationResult InterpolationExpression::TryEvaluate(double progress, double from, double to) const noexcept
{
Machine machine;
machine.progress = progress;
machine.from = from;
machine.to = to;
for (const auto instruction : code_)
{
    if (const Fault fault = instruction.step(machine, instruction.number))
        return *fault;
    if (!machine.count || !std::isfinite(machine.Top()))
        return InterpolationFault::NonFinite;
}
return machine.stack[0];
}
InterpolationResult TryEvaluateInterpolation(const EffectCommand &command, double progress) noexcept
{
return CurveFor(command.curve).Evaluate(command, std::clamp(progress, 0.0, 1.0));
}

#pragma once
#include "Model/Submodules/EditError.h"
#include "Model/Submodules/EffectDocument.h"
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>

// A rejected expression and the zero-based character where parsing stopped.
class InterpolationSyntaxError final : public std::invalid_argument
{
public:
InterpolationSyntaxError(const std::string &message, std::size_t position) : std::invalid_argument(message), position_(position) {}
[[nodiscard]] std::size_t Position() const noexcept { return position_; }

private:
std::size_t position_;
};

// The same rejection as a value: an editor checks text the user is still typing, where a bad expression is normal.
struct InterpolationSyntaxIssue
{
    std::string message;
    std::size_t position{};
};

// Why an evaluation has no value. Unsampled singularities in user expressions are expected at play time
// (EffectValidation samples only 129 points), so the Try forms report them without throwing.
enum class InterpolationFault
{
    NonFinite,
    BezierControlX,
    Unresolved
};
// The words the throwing forms put in their std::invalid_argument.
[[nodiscard]] std::string_view InterpolationFaultMessage(InterpolationFault fault) noexcept;
// The value, or the first fault that stopped the evaluation.
using InterpolationResult = std::variant<double, InterpolationFault>;

// Parsed once when loading a YME; evaluation never reparses or allocates.
class InterpolationExpression final
{
public:
// Throws InterpolationSyntaxError; Parse is the same check as a value.
explicit InterpolationExpression(std::string_view expression);
[[nodiscard]] static std::variant<InterpolationExpression, InterpolationSyntaxIssue> Parse(std::string_view expression);
// Throws std::invalid_argument with InterpolationFaultMessage; TryEvaluate is the same evaluation as a value.
double Evaluate(double progress, double from, double to) const;
[[nodiscard]] InterpolationResult TryEvaluate(double progress, double from, double to) const noexcept;

private:
enum class Op
{
    Number,
    Progress,
    From,
    To,
    Add,
    Subtract,
    Multiply,
    Divide,
    Power,
    Negate,
    Bezier
};
struct Instruction
{
    Op op;
    double number{};
};
struct Unparsed
{
};
InterpolationExpression(Unparsed, std::string_view expression) : source_(expression) {}
// Parses source_ into code_; the parse stops at the first issue, which keeps the cursor where it failed.
[[nodiscard]] std::optional<InterpolationSyntaxIssue> Compile();
void Sum();
void Product();
void Unary();
void Power();
void Primary();
bool Take(char character);
void Emit(Op op, double value = 0);
void Fail(std::string message);
[[nodiscard]] bool Failed() const noexcept { return issue_.has_value(); }
std::string source_;
std::size_t cursor_{}, depth_{};
std::vector<Instruction> code_;
std::optional<InterpolationSyntaxIssue> issue_; // Only while Compile runs.
};
// Throws std::invalid_argument with InterpolationFaultMessage; the Try form returns the fault instead.
double EvaluateInterpolation(const EffectCommand &command, double progress);
[[nodiscard]] InterpolationResult TryEvaluateInterpolation(const EffectCommand &command, double progress) noexcept;
// Each [Interpolation] entry, compiled once; ResolveInterpolation shares it with every command naming it.
using CompiledInterpolations = std::map<std::string, std::shared_ptr<const InterpolationExpression>, std::less<>>;
// Throws std::invalid_argument for a name no [Interpolation] entry defines; the Try form returns that error.
void ResolveInterpolation(EffectCommand &command, const CompiledInterpolations &expressions);
[[nodiscard]] std::optional<EditError> TryResolveInterpolation(EffectCommand &command,
                                                               const CompiledInterpolations &expressions);

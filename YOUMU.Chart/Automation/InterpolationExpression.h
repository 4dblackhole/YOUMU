#pragma once
#include "Model/Submodules/EditError.h"
#include "Model/Submodules/EffectDocument.h"
#include <optional>
#include <string>
#include <variant>

// A rejected expression and the zero-based character where parsing stopped. An editor checks text the user is still
// typing and a loader reads files the user wrote, so a bad expression is a value, not an exception.
struct InterpolationSyntaxIssue
{
    std::string message;
    std::size_t position{};
};

// Why an evaluation has no value. Unsampled singularities in user expressions are expected at play time
// (EffectValidation samples only 129 points), so evaluation reports them as a value.
enum class InterpolationFault
{
    NonFinite,
    BezierControlX,
    Unresolved
};
// The words a diagnostic or an editor alert shows for a fault.
[[nodiscard]] std::string_view InterpolationFaultMessage(InterpolationFault fault) noexcept;
// The value, or the first fault that stopped the evaluation.
using InterpolationResult = std::variant<double, InterpolationFault>;

// Parsed once when loading a YME; evaluation never reparses or allocates.
class InterpolationExpression final
{
public:
[[nodiscard]] static std::variant<InterpolationExpression, InterpolationSyntaxIssue> Parse(std::string_view expression);
[[nodiscard]] InterpolationResult TryEvaluate(double progress, double from, double to) const noexcept;

private:
// The evaluation stack and the inputs an instruction reads; defined with the evaluator.
struct Machine;
// What one instruction does to the stack. The parser emits each next to the syntax it compiles, so an operator's
// meaning stays with its grammar rule. A fault stops the evaluation.
using Step = std::optional<InterpolationFault> (*)(Machine &machine, double number) noexcept;
struct Instruction
{
    Step step;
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
void Emit(Step step, double value = 0);
void Fail(std::string message);
[[nodiscard]] bool Failed() const noexcept { return issue_.has_value(); }
std::string source_;
std::size_t cursor_{}, depth_{};
std::vector<Instruction> code_;
std::optional<InterpolationSyntaxIssue> issue_; // Only while Compile runs.
};
[[nodiscard]] InterpolationResult TryEvaluateInterpolation(const EffectCommand &command, double progress) noexcept;
// Each [Interpolation] entry, compiled once; TryResolveInterpolation shares it with every command naming it.
using CompiledInterpolations = std::map<std::string, std::shared_ptr<const InterpolationExpression>, std::less<>>;
// Points a command's named curve at its compiled entry; the error when no [Interpolation] entry defines the name.
[[nodiscard]] std::optional<EditError> TryResolveInterpolation(EffectCommand &command,
                                                               const CompiledInterpolations &expressions);

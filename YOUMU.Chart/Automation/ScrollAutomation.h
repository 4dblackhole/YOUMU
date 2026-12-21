#pragma once
#include "Model/Submodules/CompiledChart.h"
#include "Model/Submodules/EditError.h"
#include <optional>
#include <variant>

// Cumulative scroll-speed (#ScrollSpeed) distance, compiled once; queries are binary searches. The default has no scroll
// commands: the distance is the elapsed time.
class ScrollAutomation final
{
public:
ScrollAutomation() = default;
// The compiled scroll speed track of `commands`, or why it cannot be played: a curve that has no positive, finite
// value between the samples the effect check takes, or one too detailed to compile.
[[nodiscard]] static std::variant<ScrollAutomation, EditError> TryCreate(
    const std::vector<CompiledEffectCommand> &commands);
long double Distance(RhythmTime target, RhythmTime current) const;
double MinimumMultiplier() const noexcept
{
    return minimum_;
}

private:
struct Piece
{
    long double begin{}, end{}, cumulative{};
    double first{1}, middle{1}, last{1};
};
static long double Integral(const Piece &piece, long double progress);
// Fills the pieces from a non-empty track sorted by time.
[[nodiscard]] std::optional<EditError> Compile(const std::vector<CompiledEffectCommand> &track);
[[nodiscard]] std::optional<EditError> Subdivide(const CompiledEffectCommand &, long double begin, long double end,
                                                 unsigned depth);
long double At(RhythmTime) const;
std::vector<Piece> pieces_;
long double cumulative_{};
long double firstTime_{}, lastTime_{};
double lastValue_{1}, minimum_{1};
};

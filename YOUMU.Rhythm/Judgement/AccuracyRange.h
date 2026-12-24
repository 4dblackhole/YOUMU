#pragma once

#include "Common/RhythmTypes.h"
#include "Judgement/AccuracyScore.h"
#include "Judgement/JudgeLevel.h"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

enum class JudgementGrade : std::uint8_t
{
Max,
Perfect,
Great,
Good,
Bad,
Miss,
Unjudged,
};

struct JudgementBand
{
JudgementGrade grade{JudgementGrade::Miss};
RhythmDuration halfWindow{};
double boundaryScoreRate{};
};

struct JudgementResult
{
JudgementGrade grade{JudgementGrade::Miss};
RhythmDuration signedError{};
double scoreRate{};
// How far into its grade's window the error lies: 0 at the end of the more accurate grade's window, 1 at the end of its
// own. 0 for MAX, which has none before it, and for a result no error was measured for. For display: a grade may score
// the same all through its window (PERFECT), so the score does not tell it. It counts for no accuracy, score or HP.
double windowPosition{};
};

class AccuracyRange final
{
public:
static constexpr std::size_t BandCount = 5;
static constexpr double DefaultLevel = JudgeLevel::Default;

explicit AccuracyRange(std::string id = "default", JudgeLevel level = {});
AccuracyRange(std::string id, JudgeLevel level, std::array<JudgementBand, BandCount> level50Bands,
              RhythmDuration extraHalfWindow = RhythmDuration::zero());

[[nodiscard]] std::string_view Id() const noexcept;
[[nodiscard]] JudgeLevel Level() const noexcept;
void SetLevel(JudgeLevel level);
[[nodiscard]] const std::array<JudgementBand, BandCount> &Bands() const noexcept;
[[nodiscard]] RhythmDuration HalfWindow(JudgementGrade grade) const noexcept;
[[nodiscard]] JudgementResult Evaluate(RhythmTime noteTime, RhythmTime inputTime) const noexcept;
[[nodiscard]] bool IsWithin(JudgementGrade outerGrade, RhythmTime noteTime, RhythmTime inputTime) const noexcept;
// The one grade of a note's hits (a big note's two): the most accurate of MAX, PERFECT and GREAT whose boundary
// score their average reaches, otherwise GOOD. MAX and PERFECT may score the same, so MAX also takes every hit at
// MAX: leastAccurateHit is the worst grade among them (user decision).
[[nodiscard]] JudgementGrade GradeForHits(AccuracyScore average, JudgementGrade leastAccurateHit) const noexcept;

[[nodiscard]] static std::array<JudgementBand, BandCount> DefaultLevel50Bands() noexcept;

private:
void RebuildScaledBands();

RhythmDuration extraHalfWindow_{};
std::string id_;
JudgeLevel level_;
std::array<JudgementBand, BandCount> level50Bands_{};
std::array<JudgementBand, BandCount> scaledBands_{};
};

[[nodiscard]] bool IsAtLeastAsAccurateAs(JudgementGrade grade, JudgementGrade outerGrade) noexcept;

#include "DifficultyRules.h"
#include "Catalog/ChartHash.h"
#include "Judgement/AccuracyRange.h"
#include "Mode/PlayGameModeFactory.h"
#include "Parsing/ChartParser.h"
#include "RhythmDifficulty/Core/ChartMeasure.h"
#include "RhythmDifficulty/Core/ParameterFile.h"
#include "RhythmDifficulty/Core/Version.h"
#include "Taiko/TaikoModeOptions.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <utility>

namespace
{
    // The module's goals in the order of DifficultyGoal, and its keyboard assumptions in the order of DifficultyStrokes,
    // by the names it keeps for them.
    constexpr std::array<std::string_view, DifficultyGoalCount> GoalKeys{"perfect",     "full_combo",  "accuracy_99",
                                                                         "accuracy_96", "accuracy_90", "accuracy_85"};
    constexpr std::array<std::string_view, DifficultyStrokesCount> AssumptionKeys{"keyboard",
                                                                                  "keyboard_double_strokes"};
    template <class Entries> consteval std::size_t IndexOf(const Entries &entries, const std::string_view key)
    {
        std::size_t index = 0;
        while (entries[index].key != key) // A missing name reads past the end, which does not compile.
            ++index;
        return index;
    }
    template <std::size_t Count, class Entries>
    consteval std::array<std::size_t, Count> IndicesOf(const Entries &entries,
                                                       const std::array<std::string_view, Count> &keys)
    {
        std::array<std::size_t, Count> indices{};
        for (std::size_t i = 0; i < Count; ++i)
            indices[i] = IndexOf(entries, keys[i]);
        return indices;
    }
    constexpr auto GoalIndices = IndicesOf(rhythm_difficulty::Goals, GoalKeys);
    constexpr auto AssumptionIndices = IndicesOf(rhythm_difficulty::Assumptions, AssumptionKeys);

    double Milliseconds(const RhythmDuration duration)
    {
        return std::chrono::duration<double, std::milli>(duration).count();
    }

    // The module's note types are the game's own (PatternNote::keyType).
    rhythm_difficulty::ChartInput InputOf(const PatternDocument &pattern, const std::vector<PlayedNote> &notes)
    {
        rhythm_difficulty::ChartInput input{.mode = pattern.mode, .notes = {}};
        input.notes.reserve(notes.size());
        for (const auto &note : notes)
            input.notes.push_back({note.time, note.keyType, note.end});
        return input;
    }

    std::optional<ChartDifficulty> EasiestGrades(const std::vector<rhythm_difficulty::StyleGoals> &goals)
    {
        ChartDifficulty difficulty;
        for (std::size_t strokes = 0; strokes < DifficultyStrokesCount; ++strokes)
            for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
            {
                const auto &assumption = rhythm_difficulty::Assumptions[AssumptionIndices[strokes]];
                const auto *const easiest = rhythm_difficulty::EasiestStyle(goals, assumption, GoalIndices[goal]);
                if (easiest == nullptr)
                    return std::nullopt;
                difficulty.grades[strokes][goal] = easiest->skills[GoalIndices[goal]];
            }
        return difficulty;
    }
} // namespace

struct DifficultyRules::State
{
    explicit State(rhythm_difficulty::ParameterFile parameters)
        : file(std::move(parameters)), level(rhythm_difficulty::ScaleFor(file.level)),
          text(std::format("measure = {}\nnotes = {}\n{}", rhythm_difficulty::MeasureVersion, DifficultyNotesRevision,
                           rhythm_difficulty::SettingsText(file)))
    {
    }
    rhythm_difficulty::ParameterFile file;
    rhythm_difficulty::LevelScale level;
    std::string text;
};

DifficultyWindows DifficultyWindows::At(const JudgeLevel level)
{
    const AccuracyRange range("Difficulty", level);
    return {range.HalfWindow(JudgementGrade::Great), range.HalfWindow(JudgementGrade::Good)};
}

DifficultyRules::DifficultyRules() : DifficultyRules(std::make_unique<const State>(rhythm_difficulty::ParameterFile{}))
{
}

DifficultyRules::DifficultyRules(std::unique_ptr<const State> state) noexcept : state_(std::move(state))
{
}

DifficultyRules DifficultyRules::Read(std::istream &parameters)
{
    return DifficultyRules(std::make_unique<const State>(rhythm_difficulty::ReadParameters(parameters)));
}

DifficultyRules::~DifficultyRules() = default;
DifficultyRules::DifficultyRules(DifficultyRules &&) noexcept = default;
DifficultyRules &DifficultyRules::operator=(DifficultyRules &&) noexcept = default;

const std::string &DifficultyRules::Text() const noexcept
{
    return state_->text;
}

DifficultyMeasurement DifficultyRules::Measure(const PatternDocument &pattern, const std::stop_token stop) const
{
    const auto mode = TryCreatePlayGameMode(pattern.mode);
    const auto notes = mode ? mode->PlayedNotes(pattern) : std::nullopt;
    if (!notes || notes->empty())
        return DifficultyUnknown{};
    const auto widths = DifficultyWindows::At(pattern.judgementLevel);
    const rhythm_difficulty::JudgementWindows windows{.greatMs = Milliseconds(widths.great),
                                                      .okMs = Milliseconds(widths.good)};
    const auto input = InputOf(pattern, *notes);
    const auto measured =
        rhythm_difficulty::MeasureGoals({.chart = input, .windows = windows, .file = state_->file, .stop = stop});
    if (measured.end == rhythm_difficulty::MeasureEnd::Stopped)
        return DifficultyStopped{};
    if (measured.end != rhythm_difficulty::MeasureEnd::Measured)
        return DifficultyUnknown{};
    // The list assumes a player who may use mono buzz.
    if (const auto difficulty = EasiestGrades(measured.goals.withBuzz))
        return *difficulty;
    return DifficultyUnknown{};
}

DifficultyMeasurement DifficultyRules::MeasureFile(const std::filesystem::path &pattern,
                                                   const std::string_view chartHash, const std::stop_token stop) const
{
    if (TryChartFileHash(pattern) != chartHash)
        return DifficultyUnknown{};
    const auto parsed = ChartParser{}.ParsePatternFile(pattern);
    const bool broken = std::ranges::any_of(parsed.diagnostics, [](const Diagnostic &diagnostic) {
        return diagnostic.severity == DiagnosticSeverity::Error;
    });
    return broken ? DifficultyMeasurement{DifficultyUnknown{}} : Measure(parsed.document, stop);
}

std::optional<double> DifficultyRules::Shown(const double grade, const DifficultyScale scale) const noexcept
{
    const auto &curve = scale == DifficultyScale::Level ? state_->level : state_->file.stars;
    const double shown = curve.LevelOf(grade);
    return std::isfinite(shown) ? std::optional{shown} : std::nullopt;
}

DifficultyStrokes DifficultyStrokesFor(const PlayOptions &options)
{
    return TaikoMaxStrokes(options) == TaikoMinimumStrokes ? DifficultyStrokes::One : DifficultyStrokes::Two;
}

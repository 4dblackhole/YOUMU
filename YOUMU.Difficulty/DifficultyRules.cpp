#include "DifficultyRules.h"
#include "Catalog/ChartHash.h"
#include "Catalog/OsuChartFile.h"
#include "Judgement/AccuracyRange.h"
#include "Mode/PlayGameModeFactory.h"
#include "Parsing/ChartParser.h"
#include "RhythmDifficulty/Core/ChartMeasure.h"
#include "RhythmDifficulty/Core/ParameterFile.h"
#include "RhythmDifficulty/Core/Version.h"
#include "Taiko/TaikoModeOptions.h"
#include "Utility/SharedFile.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <limits>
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

    // How the reading grade grows with the rate, as a power. Fitted to 113 osu!taiko charts measured at 0.75 to 2.00: it
    // leaves the smallest difference in the shown level. The physical grade needs no such number: the module's strokes ask in
    // proportion to their speed, and physicalPower puts that on the difficulty's scale.
    constexpr double ReadingRatePower = 0.89;

    double Milliseconds(const RhythmDuration duration)
    {
        return std::chrono::duration<double, std::milli>(duration).count();
    }

    // A chart as the module takes it.
    struct ModuleChart
    {
        rhythm_difficulty::ChartInput input;
        rhythm_difficulty::JudgementWindows windows;

        // Puts it into the time a player has who plays it at `rate`.
        void PlayAt(const DifficultyRate rate)
        {
            if (rate.IsOriginal())
                return;
            for (auto &note : input.notes)
            {
                note.time = Scaled(note.time, DifficultyRate::StepsPerOne, rate.Steps());
                if (note.end)
                    note.end = Scaled(*note.end, DifficultyRate::StepsPerOne, rate.Steps());
            }
            windows.greatMs /= rate.Multiplier();
            windows.okMs /= rate.Multiplier();
        }
        // time * times / over, rounded once.
        template <class Duration>
        [[nodiscard]] static Duration Scaled(const Duration time, const int times, const int over)
        {
            return Duration{std::llround(static_cast<double>(time.count()) * times / over)};
        }
    };
    // Nothing for a chart without notes. The module's note types are the game's own (PatternNote::keyType).
    std::optional<ModuleChart> ChartOf(const std::string_view mode, const JudgeLevel level,
                                       const std::vector<PlayedNote> &notes)
    {
        if (notes.empty())
            return std::nullopt;
        const auto widths = DifficultyWindows::At(level);
        ModuleChart chart{{.mode = std::string(mode), .notes = {}},
                          {.greatMs = Milliseconds(widths.great), .okMs = Milliseconds(widths.good)}};
        chart.input.notes.reserve(notes.size());
        for (const auto &note : notes)
            chart.input.notes.push_back({note.time, note.keyType, note.end});
        return chart;
    }
    // Nothing for a chart that has no difficulty: no notes, or a mode that is not measured.
    std::optional<ModuleChart> ChartOf(const PatternDocument &pattern)
    {
        const auto mode = TryCreatePlayGameMode(pattern.mode);
        const auto notes = mode ? mode->PlayedNotes(pattern) : std::nullopt;
        return notes ? ChartOf(pattern.mode, pattern.judgementLevel, *notes) : std::nullopt;
    }
    // The next two give nothing for a file that changed since it was hashed or cannot be played.
    std::optional<ModuleChart> ReadOsuChart(const std::filesystem::path &path, const std::string_view chartHash,
                                            const IOsuChartReader &reader)
    {
        const auto file = ReadOsuChartFile(path);
        const auto *const read = std::get_if<OsuChartText>(&file);
        if (read == nullptr || read->chartHash != chartHash)
            return std::nullopt;
        const auto chart = reader.Read(read->text, path, {});
        const auto *const timed = std::get_if<TimedChart>(&chart);
        return timed != nullptr ? ChartOf(OsuChartMode, timed->judgementLevel, PlayedNotesOf(*timed)) : std::nullopt;
    }
    std::optional<ModuleChart> ReadPattern(const std::filesystem::path &pattern, const std::string_view chartHash)
    {
        // The hash and the notes are of the same bytes: the editor may save the file at any time.
        const auto text = ReadWholeFile(pattern);
        if (!text || ChartBytesHash(*text) != chartHash)
            return std::nullopt;
        auto parsed = ChartParser{}.ParsePattern(*text, pattern);
        const bool broken = std::ranges::any_of(parsed.diagnostics, [](const Diagnostic &diagnostic) {
            return diagnostic.severity == DiagnosticSeverity::Error;
        });
        return broken ? std::nullopt : ChartOf(parsed.document);
    }
    // `osuCharts`: none leaves the .osu files out.
    std::optional<ModuleChart> ReadChart(const std::filesystem::path &path, const std::string_view chartHash,
                                         const IOsuChartReader *const osuCharts)
    {
        if (!IsOsuChartFile(path))
            return ReadPattern(path, chartHash);
        return osuCharts != nullptr ? ReadOsuChart(path, chartHash, *osuCharts) : std::nullopt;
    }

    // Puts the module's physical and reading values on the scale of its difficulty: what the difficulty would be if the
    // other value were nothing.
    double PhysicalAlone(const double physical, const rhythm_difficulty::StyleParameters &parameters)
    {
        return rhythm_difficulty::JoinedDifficulty(physical, 0.0, parameters);
    }
    double ReadingAlone(const double reading, const rhythm_difficulty::StyleParameters &parameters)
    {
        return rhythm_difficulty::JoinedDifficulty(0.0, reading, parameters);
    }

    std::vector<StyleGrades> GradesOf(const std::vector<rhythm_difficulty::StyleGoals> &goals,
                                      const rhythm_difficulty::StyleParameters &parameters)
    {
        std::vector<StyleGrades> styles;
        styles.reserve(goals.size());
        for (const auto &style : goals)
        {
            auto &grades = styles.emplace_back();
            for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
            {
                const auto index = GoalIndices[goal];
                const double total = style.skills[index];
                // The module solves a goal from the values on their own scale. Put on the difficulty's scale only then, a
                // chart of many even hits can come out over the difficulty, which one side alone never asks.
                grades[goal] = {.physical = std::min(PhysicalAlone(style.physicals[index], parameters), total),
                                .reading = std::min(ReadingAlone(style.readings[index], parameters), total),
                                .total = total,
                                .way = {.mash = style.mashes[index], .buzzes = style.buzzes[index]}};
            }
        }
        return styles;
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
    // No chart: there is no difficulty.
    [[nodiscard]] DifficultyMeasurement Measure(const std::optional<ModuleChart> &chart,
                                                const std::stop_token &stop) const;
    // The same at `rate`.
    [[nodiscard]] DifficultyMeasurement MeasureAt(std::optional<ModuleChart> chart, const DifficultyRate rate,
                                                  const std::stop_token &stop) const
    {
        if (chart)
            chart->PlayAt(rate);
        return Measure(chart, stop);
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

DifficultyRules::DifficultyRules(const IOsuChartReader *const osuCharts)
    : DifficultyRules(std::make_unique<const State>(rhythm_difficulty::ParameterFile{}))
{
    osuCharts_ = osuCharts;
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

DifficultyMeasurement DifficultyRules::State::Measure(const std::optional<ModuleChart> &chart,
                                                     const std::stop_token &stop) const
{
    if (!chart)
        return DifficultyUnknown{};
    const auto measured = rhythm_difficulty::MeasureGoals(
        {.chart = chart->input, .windows = chart->windows, .file = file, .stop = stop});
    if (measured.end == rhythm_difficulty::MeasureEnd::Stopped)
        return DifficultyStopped{};
    if (measured.end != rhythm_difficulty::MeasureEnd::Measured)
        return DifficultyUnknown{};
    // The list assumes a player who may use mono buzz.
    const auto difficulty = EasiestGrades(measured.goals.withBuzz);
    if (!difficulty)
        return DifficultyUnknown{};
    const auto &parameters = file.style;
    return DifficultyValues{*difficulty,
                            {.plain = GradesOf(measured.goals.withoutBuzz, parameters),
                             .buzzing = GradesOf(measured.goals.withBuzz, parameters)}};
}

DifficultyMeasurement DifficultyRules::Measure(const PatternDocument &pattern, const DifficultyRate rate,
                                               const std::stop_token stop) const
{
    return state_->MeasureAt(ChartOf(pattern), rate, stop);
}

DifficultyMeasurement DifficultyRules::MeasureFile(const std::filesystem::path &pattern, const std::string_view chartHash,
                                                   const DifficultyRate rate, const std::stop_token stop) const
{
    return state_->MeasureAt(ReadChart(pattern, chartHash, osuCharts_), rate, stop);
}

std::optional<DifficultyGraph> DifficultyRules::MeasureGraph(const std::filesystem::path &pattern,
                                                             const std::string_view chartHash, const DifficultyRate rate,
                                                             const std::size_t style, const DifficultyWay &way,
                                                             const std::stop_token stop) const
{
    const auto styles = rhythm_difficulty::PlayStyles();
    auto chart = ReadChart(pattern, chartHash, osuCharts_);
    const bool known = style < styles.size() && way.mash < rhythm_difficulty::MashJudgements.size();
    if (!chart || !known)
        return std::nullopt;
    chart->PlayAt(rate);
    const auto measured = rhythm_difficulty::MeasureStyleGraph(
        {.chart = chart->input, .windows = chart->windows, .file = state_->file, .stop = stop}, styles[style],
        {.mash = way.mash, .buzzes = way.buzzes});
    if (measured.end != rhythm_difficulty::MeasureEnd::Measured)
        return std::nullopt;
    const auto &parameters = state_->file.style;
    DifficultyGraph graph;
    graph.hits.reserve(measured.times.size());
    for (std::size_t hit = 0; hit < measured.times.size(); ++hit)
    {
        const auto &note = measured.style.notes[hit];
        graph.hits.push_back({.time = ModuleChart::Scaled(measured.times[hit], rate.Steps(), DifficultyRate::StepsPerOne),
                              .physical = PhysicalAlone(note.physical, parameters),
                              .reading = ReadingAlone(note.reading, parameters),
                              .total = note.difficulty});
    }
    return graph;
}

RateConversion DifficultyRules::ConversionTo(const double multiplier, const DifficultyRate measured) const noexcept
{
    const double ratio = multiplier / measured.Multiplier();
    if (std::abs(ratio - 1.0) < DifficultyRate::Rounding)
        return {};
    const auto &style = state_->file.style;
    return {std::pow(ratio, style.physicalPower), std::pow(ratio, ReadingRatePower), style.joinPower};
}

namespace
{
    // x to a power of the module's; it is 3 unless a parameter file says otherwise, and a list raises tens of thousands of
    // grades to it on one frame.
    [[nodiscard]] double Raised(const double x, const double power) noexcept
    {
        constexpr double Cube = 3.0;
        return power == Cube ? x * x * x : std::pow(x, power);
    }
} // namespace

RateConversion::RateConversion(const double physical, const double reading, const double joinPower) noexcept
    : physical_(physical), reading_(reading), joinPower_(joinPower), physicalPart_(Raised(physical, joinPower)),
      readingPart_(Raised(reading, joinPower))
{
}

void RateConversion::Convert(double &physical, double &reading, double &total) const noexcept
{
    if (physical_ == 1.0 && reading_ == 1.0)
        return;
    const double physicalPart = Raised(physical, joinPower_), readingPart = Raised(reading, joinPower_);
    const double before = physicalPart + readingPart;
    physical *= physical_;
    reading *= reading_;
    // Neither side asks anything, or no skill reaches the goal: nothing to work the total out from.
    if (before > 0.0 && std::isfinite(before))
    {
        const double after = physicalPart * physicalPart_ + readingPart * readingPart_;
        total *= std::pow(after / before, 1.0 / joinPower_);
    }
    physical = std::min(physical, total);
    reading = std::min(reading, total);
}

void RateConversion::Convert(DifficultyTable &table) const noexcept
{
    for (auto *const list : {&table.plain, &table.buzzing})
        for (auto &style : *list)
            for (auto &grade : style)
                Convert(grade.physical, grade.reading, grade.total);
}

void RateConversion::Convert(DifficultyGraph &graph) const noexcept
{
    for (auto &hit : graph.hits)
        Convert(hit.physical, hit.reading, hit.total);
}

std::span<const DifficultyStyle> DifficultyRules::Styles()
{
    static const auto styles = [] {
        std::vector<DifficultyStyle> list;
        for (const auto &style : rhythm_difficulty::PlayStyles())
            list.push_back({.name = style.name,
                            .tool = style.sticks ? DifficultyTool::Drum : DifficultyTool::Keyboard,
                            .strokes = style.doubleStrokes ? DifficultyStrokes::Two : DifficultyStrokes::One});
        return list;
    }();
    return styles;
}

std::optional<std::size_t> DifficultyRules::FindStyle(const std::string_view name)
{
    const auto styles = Styles();
    const auto found = std::ranges::find(styles, name, &DifficultyStyle::name);
    return found != styles.end() ? std::optional{static_cast<std::size_t>(found - styles.begin())} : std::nullopt;
}

std::vector<DifficultyParameter> DifficultyRules::Parameters() const
{
    std::vector<DifficultyParameter> parameters;
    for (auto &value : rhythm_difficulty::NamedValues(state_->file))
        parameters.push_back({value.name, std::move(value.text)});
    return parameters;
}

std::optional<double> DifficultyRules::Shown(const double grade, const DifficultyScale scale) const noexcept
{
    const auto &curve = scale == DifficultyScale::Level ? state_->level : state_->file.stars;
    const double shown = curve.LevelOf(grade);
    return std::isfinite(shown) ? std::optional{shown} : std::nullopt;
}

DifficultyStrokes DifficultyStrokesFor(const PlayOptionValues &options)
{
    return TaikoMaxStrokes(options) == TaikoMinimumStrokes ? DifficultyStrokes::One : DifficultyStrokes::Two;
}

ListedStyles ListedStylesOf(const DifficultyTable &table)
{
    ListedStyles styles(table.buzzing.size());
    for (std::size_t style = 0; style < styles.size(); ++style)
        for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
        {
            const auto &grade = table.buzzing[style][goal];
            styles[style].total[goal] = grade.total;
            styles[style].physical[goal] = grade.physical;
            styles[style].reading[goal] = grade.reading;
        }
    return styles;
}

GoalGrades GradesFor(const ListedStyles &styles, const DifficultyBasis &basis, const DifficultyStrokes strokes,
                     const DifficultyType type, const RateConversion &conversion)
{
    GoalGrades lowest, shown;
    lowest.fill(std::numeric_limits<double>::infinity());
    shown.fill(std::numeric_limits<double>::infinity());
    const double least = conversion.LeastFactor();
    const auto take = [&](const ListedStyle &style) {
        for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
        {
            // Most ways of playing are too hard to be the easiest at any rate: they need no conversion.
            if (style.total[goal] * least >= lowest[goal])
                continue;
            double physical = style.physical[goal], reading = style.reading[goal], total = style.total[goal];
            conversion.Convert(physical, reading, total);
            if (total >= lowest[goal])
                continue;
            lowest[goal] = total;
            shown[goal] = type == DifficultyType::Physical ? physical : total;
        }
    };
    if (basis.style)
    {
        if (*basis.style < styles.size())
            take(styles[*basis.style]);
        return shown;
    }
    const auto known = DifficultyRules::Styles();
    const std::size_t counted = std::min(known.size(), styles.size());
    for (std::size_t style = 0; style < counted; ++style)
        if (Plays(known[style], basis.tool, strokes))
            take(styles[style]);
    return shown;
}

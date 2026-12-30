#include "Difficulty/SongDifficulties.h"
#include "Mode/PlayGameModeFactory.h"
#include <algorithm>
#include <utility>

std::optional<DifficultyKey> DifficultyKeyOf(const SongCatalogPattern &pattern)
{
    const bool playable = pattern.noteCount.value_or(0) > 0 && IsSupportedPlayGameMode(pattern.pattern.mode);
    if (!playable || !pattern.chartHash)
        return std::nullopt;
    return DifficultyKey{*pattern.chartHash, DifficultyWindows::At(pattern.pattern.judgementLevel)};
}

void SongDifficulties::Enter(const DifficultyView &view)
{
    entered_ = true;
    orderWait_ = 0;
    view_ = view;
    static_cast<void>(source_.Poll());
    selection_.UpdateCharts([this](SongCatalogPattern &pattern) { ShowOn(pattern); });
    if (!selection_.CatalogLoading())
        CatalogFinished();
    SetMeasuring(true);
}

void SongDifficulties::Leave() noexcept
{
    entered_ = false;
    details_.Close();
    if (std::exchange(measuring_, false))
        source_.Stop();
}

void SongDifficulties::SetMeasuring(const bool measuring)
{
    if (std::exchange(measuring_, measuring) == measuring)
        return;
    if (measuring)
        source_.Start();
    else
        source_.Stop();
}

void SongDifficulties::Fill(const std::span<SongCatalogEntry> songs) const
{
    for (auto &song : songs)
        for (auto &pattern : song.patterns)
            ShowOn(pattern);
}

void SongDifficulties::CatalogFinished()
{
    if (!entered_)
        return;
    std::vector<DifficultyChart> charts;
    for (const auto &song : selection_.Catalog().songs)
        for (const auto &pattern : song.patterns)
            AddMissing(pattern, Look(pattern, view_), charts);
    source_.SetCharts(std::move(charts));
}

SongDifficulties::Listed SongDifficulties::Look(const SongCatalogPattern &pattern, const DifficultyView &view) const
{
    Listed listed{DifficultyKeyOf(pattern), view.MultiplierFor(pattern)};
    if (listed.key)
        listed.value = source_.Find(*listed.key);
    return listed;
}

void SongDifficulties::AddMissing(const SongCatalogPattern &pattern, Listed listed, std::vector<DifficultyChart> &charts)
{
    if (!listed.key || !listed.multiplier)
        return;
    const auto rate = DifficultyRate::Nearest(*listed.multiplier);
    const auto known = listed.value != nullptr ? std::optional{listed.value->rate} : std::nullopt;
    if (known != rate)
        charts.push_back({pattern.patternPath, std::move(*listed.key), *pattern.noteCount, rate, known});
}

SongDifficulties::Change SongDifficulties::Update(const DifficultyView &view, const double deltaSeconds,
                                                  const bool measures)
{
    SetMeasuring(measures);
    const auto *const selected = selection_.SelectedPattern();
    source_.Choose(selected != nullptr ? DifficultyKeyOf(*selected) : std::nullopt, deltaSeconds);
    auto news = source_.Poll();
    details_.Poll();
    if (news.problem)
        problem_ = std::move(news.problem);
    const bool viewed = view != view_, sameRate = view.PlaysAsFastAs(view_);
    view_ = view;
    // A list still being scanned is asked for when it is whole.
    const bool asks = !sameRate && !selection_.CatalogLoading();
    std::vector<DifficultyChart> missing;
    if (viewed)
        selection_.UpdateCharts([&](SongCatalogPattern &pattern) {
            auto listed = Look(pattern, view_);
            Show(pattern, listed);
            if (asks)
                AddMissing(pattern, std::move(listed), missing);
        });
    else if (!news.charts.empty())
        selection_.UpdateCharts([this, &news](SongCatalogPattern &pattern) {
            if (pattern.chartHash && news.charts.contains(*pattern.chartHash))
                ShowOn(pattern);
        });
    if (asks)
    {
        orderWait_ = missing.empty() ? 0 : OrderWaitSeconds;
        source_.SetCharts(std::move(missing));
        if (orderWait_ > 0)
            return Change::Numbers;
    }
    const bool waited = orderWait_ > 0;
    if (waited)
        orderWait_ = news.settled ? 0 : std::max(orderWait_ - deltaSeconds, 0.0);
    const bool orders = waited ? orderWait_ == 0 : viewed || news.settled;
    if (orders)
        return ListChange();
    return viewed || !news.charts.empty() ? Change::Numbers : Change::None;
}

SongDifficulties::Change SongDifficulties::ListChange() const
{
    const bool ordered = selection_.Sort() == SongSelectionState::SortMode::Difficulty;
    return ordered || selection_.Filter().IsRowActive(SongFilterRow::Difficulty) ? Change::List : Change::Numbers;
}

void SongDifficulties::Show(SongCatalogPattern &pattern, const Listed &listed) const
{
    const auto grades = GradesIn(listed, view_);
    pattern.calculatedDifficulty.reset();
    pattern.difficultyGoals.clear();
    if (!grades)
        return;
    pattern.difficultyGoals.reserve(DifficultyGoalCount);
    for (const double grade : *grades)
        pattern.difficultyGoals.push_back(source_.Rules().Shown(grade, view_.scale));
    pattern.calculatedDifficulty = pattern.difficultyGoals[static_cast<std::size_t>(view_.goal)];
}

std::optional<GoalGrades> SongDifficulties::GradesIn(const Listed &listed, const DifficultyView &view) const
{
    if (listed.value == nullptr || !listed.multiplier)
        return std::nullopt;
    return GradesFor(listed.value->styles, view.basis, view.strokes, view.type,
                     source_.Rules().ConversionTo(*listed.multiplier, listed.value->rate));
}

std::optional<double> SongDifficulties::NumberWith(const SongCatalogPattern &pattern, const PlayOptions &options) const
{
    auto view = view_;
    view.accelerateUnit = options.accelerateUnit;
    view.accelerate = options.accelerate;
    const auto grades = GradesIn(Look(pattern, view), view);
    return grades ? source_.Rules().Shown((*grades)[static_cast<std::size_t>(view.goal)], view.scale) : std::nullopt;
}

std::optional<std::string> SongDifficulties::TakeProblem()
{
    return std::exchange(problem_, std::nullopt);
}

#include "Difficulty/SongDifficulties.h"
#include "Mode/PlayGameModeFactory.h"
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
            if (auto key = DifficultyKeyOf(pattern); key && !source_.Find(*key))
                charts.push_back({pattern.patternPath, std::move(*key), *pattern.noteCount});
    source_.SetCharts(std::move(charts));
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
    const bool viewed = view != view_;
    view_ = view;
    if (viewed)
        selection_.UpdateCharts([this](SongCatalogPattern &pattern) { ShowOn(pattern); });
    else if (!news.charts.empty())
        selection_.UpdateCharts([this, &news](SongCatalogPattern &pattern) {
            if (pattern.chartHash && news.charts.contains(*pattern.chartHash))
                ShowOn(pattern);
        });
    if (viewed || news.settled)
        return ListChange();
    return news.charts.empty() ? Change::None : Change::Numbers;
}

SongDifficulties::Change SongDifficulties::ListChange() const
{
    const bool ordered = selection_.Sort() == SongSelectionState::SortMode::Difficulty;
    return ordered || selection_.Filter().IsRowActive(SongFilterRow::Difficulty) ? Change::List : Change::Numbers;
}

void SongDifficulties::ShowOn(SongCatalogPattern &pattern) const
{
    const auto key = DifficultyKeyOf(pattern);
    const auto *const difficulty = key ? source_.Find(*key) : nullptr;
    pattern.calculatedDifficulty.reset();
    pattern.difficultyGoals.clear();
    if (difficulty == nullptr)
        return;
    pattern.difficultyGoals.reserve(DifficultyGoalCount);
    for (const double grade : difficulty->grades[static_cast<std::size_t>(view_.strokes)])
        pattern.difficultyGoals.push_back(source_.Rules().Shown(grade, view_.scale));
    pattern.calculatedDifficulty = pattern.difficultyGoals[static_cast<std::size_t>(view_.goal)];
}

std::optional<std::string> SongDifficulties::TakeProblem()
{
    return std::exchange(problem_, std::nullopt);
}

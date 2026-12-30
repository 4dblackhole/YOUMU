#pragma once
#include "Difficulty/ChartDifficulties.h"
#include "Difficulty/DifficultyDetails.h"
#include "GameScene/MusicSelectScene/Submodules/SongSelectionState.h"
#include <optional>
#include <span>
#include <string>

// What a chart's shown difficulty is: the options' number, goal, type and way of playing, and the strokes of the play
// options.
struct DifficultyView
{
    DifficultyScale scale{DifficultyScale::Level};
    DifficultyGoal goal{DifficultyGoal::Accuracy96};
    DifficultyType type{DifficultyType::Total};
    DifficultyBasis basis;
    DifficultyStrokes strokes{DifficultyStrokes::Two};
    friend bool operator==(const DifficultyView &, const DifficultyView &) = default;
};

// The key a listed chart is measured under; nothing for one without a difficulty (no notes, a mode this build cannot
// play, a file that could not be hashed).
[[nodiscard]] std::optional<DifficultyKey> DifficultyKeyOf(const SongCatalogPattern &pattern);

// Puts the measured difficulties into one song list: every chart of it carries the number its screen shows
// (SongCatalogPattern::calculatedDifficulty and difficultyGoals), made again when the view changes, and the charts
// without one are asked for. A song library owns one beside its selection.
class SongDifficulties final
{
  public:
    // Both outlive this: the game client's measurement, and the selection of the same song library.
    SongDifficulties(ChartDifficulties &source, SongSelectionState &selection) : source_(source), selection_(selection), details_(source)
    {
    }
    SongDifficulties(const SongDifficulties &) = delete;
    SongDifficulties &operator=(const SongDifficulties &) = delete;

    // The screen comes in or goes. While another screen was shown the other song select may have measured charts of this
    // list, so every number is made again on entry; the caller lists the songs afterwards.
    void Enter(const DifficultyView &view);
    void Leave() noexcept;
    // Songs on their way into the list (a scan's batch or its result).
    void Fill(std::span<SongCatalogEntry> songs) const;
    // A finished scan is in the list: asks for its charts.
    void CatalogFinished();

    enum class Change
    {
        None,
        // Shown numbers changed. The list keeps its songs and their order.
        Numbers,
        // The list should be made again: another view, or every chart asked for has its value. Only for a list that is
        // ordered or filtered by the difficulty; any other gets Numbers.
        List,
    };
    // Each frame of the entered screen. measures: no play or editor is about to start.
    [[nodiscard]] Change Update(const DifficultyView &view, double deltaSeconds, bool measures);
    // The view of the last Update or Enter.
    [[nodiscard]] const DifficultyView &View() const noexcept { return view_; }
    // The one chart whose every value the difficulty panel shows. Leave closes it.
    [[nodiscard]] DifficultyDetails &Details() noexcept { return details_; }
    // Why a value could not be read or kept, once per reason, for the log.
    [[nodiscard]] std::optional<std::string> TakeProblem();

  private:
    void SetMeasuring(bool measuring);
    void ShowOn(SongCatalogPattern &pattern) const;
    [[nodiscard]] Change ListChange() const;

    ChartDifficulties &source_;
    SongSelectionState &selection_;
    DifficultyView view_;
    bool entered_{}, measuring_{};
    std::optional<std::string> problem_;
    DifficultyDetails details_;
};

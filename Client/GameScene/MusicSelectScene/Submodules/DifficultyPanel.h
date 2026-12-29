#pragma once
#include "Difficulty/DifficultyDetails.h"
#include "Difficulty/SongDifficulties.h"
#include "DifficultyGraphView.h"
#include "DifficultyParameterList.h"
#include "DifficultyStyleList.h"
#include "PhantomCore.h"
#include "Presentation/UiModal.h"
#include "Texts/TextCatalog.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

// The difficulty panel (Docs/Features/SongSelect.md "난이도 상세"): what every way of playing asks of the selected chart,
// each always in its own place, for the tool, strokes and mono buzz chosen here, and for the chosen one the value of each
// goal and its graph, or the numbers the charts are measured by. It opens with the view the song list shows (its tool,
// and its way of playing chosen, or the easiest without one); what is chosen here changes only the panel.
class DifficultyPanel final
{
  public:
    // canvas: the host's, which releases the panel before the Canvas. texts, theme: the game client's (or a test's),
    // which outlive every view and so this panel. skin is read only here (the icons). visuals may be null (tests).
    DifficultyPanel(PhantomCore::Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                    const UiTheme &theme, PhantomCore::ScreenVisual2DManager *visuals = nullptr);
    DifficultyPanel(const DifficultyPanel &) = delete;
    DifficultyPanel &operator=(const DifficultyPanel &) = delete;

    void Open(const DifficultyView &view);
    void Dismiss() noexcept;
    [[nodiscard]] bool IsVisible() const noexcept { return modal_.IsVisible(); }
    // Each frame while it is open: shows what details has of the chart and tells it which graph to show.
    void Follow(DifficultyDetails &details);
    void RefreshTexts();
    // The window's size changed.
    void Layout();
    void ProcessAction(const PhantomCore::Action &action);
    // keys: what a focused text field took in this Update (the Scene's keyboard router).
    void ProcessInput(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys);
    // Whether another control than at the last call may stand under a pointer that did not move: a list scrolled, or
    // the panel shows something else.
    [[nodiscard]] bool TakeMoved();

  private:
    enum class Tab : std::uint8_t
    {
        Graph,
        Parameters,
    };
    struct GoalBox
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> box, name, value, line;
    };
    void CreateGoals();
    void Refresh(DifficultyDetails &details);
    // The rows of the ways of playing the choices hold, in the module's order whatever their values.
    [[nodiscard]] std::vector<DifficultyStyleList::Row> RowsOf(const std::vector<StyleGrades> *grades,
                                                              const DifficultyRules &rules) const;
    [[nodiscard]] std::size_t GoalIndex() const noexcept { return static_cast<std::size_t>(goal_); }
    void ShowGoals(const StyleGrades *grades, const DifficultyRules &rules);
    // What the choices show is drawn again at the next Follow.
    void Changed() noexcept { seen_.reset(); }
    // A tab group or the switch reports its own change.
    [[nodiscard]] bool ProcessChoice(const PhantomCore::Action &action);

    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    UiModal modal_;
    // Nodes of the dialog body.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> tools_, strokes_, buzzLabel_, buzz_, tabs_;
    std::array<GoalBox, DifficultyGoalCount> goals_;
    DifficultyStyleList styles_;
    DifficultyGraphView graph_;
    DifficultyParameterList parameters_;

    DifficultyScale scale_{};
    DifficultyGoal goal_{};
    DifficultyTool tool_{};
    DifficultyStrokes strokeChoice_{};
    bool monoBuzz_{true};
    Tab tab_{};
    // The way of playing whose goals and graph are shown; none until there is a table.
    std::optional<std::size_t> style_;
    std::optional<std::uint64_t> seen_; // The details' revision that is shown.
    // Where the controls stand: how often the panel was filled, and how far its lists are scrolled.
    struct Places
    {
        std::uint64_t filled{}, styles{}, parameters{};
        [[nodiscard]] bool operator==(const Places &) const = default;
    };
    std::uint64_t filled_{};
    Places places_; // At the last TakeMoved.
};

#pragma once
#include <cstdint>
#include <optional>
#include "PhantomCore.h"
#include "Presentation/UiModal.h"
#include "Records/RecordFilter.h"
#include "Texts/TextCatalog.h"
#include <span>
#include <vector>

// Record filters (UI-02): Any/On/Off rows for the play options and the play results, an Any/value row for each of
// the records' mode's options (Taiko: max strokes Any/1-4), and value rows with a switch for the ranges and the
// seed. Above them the Current options switch: on, only records played with the options chosen now show, and every row
// below is off with its values kept. Apply commits a validated copy; Cancel, ✕, Escape and hiding the Scene discard the edit.
class RecordFilterPanel final
{
  public:
    // theme: the game client's (or a test's), which outlives every view and so this panel.
    explicit RecordFilterPanel(const UiTheme &theme) noexcept : theme_(theme) {}
    RecordFilterPanel(const RecordFilterPanel &) = delete;
    RecordFilterPanel &operator=(const RecordFilterPanel &) = delete;
    // skin is read only here (the modal's icons).
    void Initialize(PhantomCore::Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                    PhantomCore::ScreenVisual2DManager *visuals = nullptr);
    // modeOptions: the records' mode's own options (IPlayGameMode::OptionDefinitions).
    void Open(const RecordFilter &filter, std::vector<ModeOptionDefinition> modeOptions);
    void Close() noexcept;
    void Shutdown() noexcept;
    void SetViewport(std::uint32_t height);
    void RefreshTexts();
    [[nodiscard]] bool IsVisible() const noexcept { return modal_ && modal_->IsVisible(); }
    // As PlayOptionsPanel::Revision.
    [[nodiscard]] std::uint64_t Revision() const noexcept { return revision_; }
    bool ProcessAction(const PhantomCore::Action &action);
    // keys: what a focused text field took in this Update (the Scene's keyboard router).
    void ProcessInput(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys);
    [[nodiscard]] std::optional<RecordFilter> TakeApplied();

  private:
    static constexpr std::size_t ChoiceCount = RecordFilterFlagCount + 1; // Flags, then the scroll unit.
    static constexpr std::size_t FieldCount = 9;
    // The nodes of modeOptions_[i]: its label, then Any and one tab per value at the right end of the column
    // over a rule.
    struct ModeOptionRow
    {
        // Under the dialog body; RemoveModeOptionRows ends these borrows before it removes the nodes.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> label, rule;
        // Any, then one tab per value: one tab group.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> tabs;
    };
    // Replaces the mode option rows when the definitions differ from the shown ones.
    void ShowModeOptions(std::vector<ModeOptionDefinition> modeOptions);
    void RemoveModeOptionRows() noexcept;
    [[nodiscard]] float BodyHeight() const noexcept;
    void LayoutModeOptions(float bodyHeight);
    [[nodiscard]] std::size_t ModeOptionTab(const ModeOptionDefinition &definition) const;
    void Layout();
    void RefreshValues();
    // Paints every row as the draft and the fields' focus have it: after each change of them, not in every Update.
    void RefreshRows();
    // Shows the rows under Current options as usable, or not while it is on.
    void ShowRowsUsable();
    // The mode option tabs and the choice tabs, which take no press while Current options is on.
    [[nodiscard]] std::vector<PhantomCore::Tab> RowTabs(const std::vector<std::wstring> &labels, float minimum) const;
    // Takes what the fields hold into the draft, and paints the rows when that or the focused field changed.
    void FollowFields();
    void TryApply();
    // A tab group or a switch reports its own change (SelectionChanged, ValueCommitted); true when one of ours did.
    bool ProcessChoice(const PhantomCore::Action &action);
    void Reset();
    // Borrowed at Initialize from SongRecordView, whose owner keeps the Canvas (owner of these nodes) and the
    // texts until Shutdown.
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    PhantomCore::Borrowed<const UiTheme> theme_;
    std::optional<UiModal> modal_; // Made by Initialize; Shutdown releases it before the host's Canvas.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> currentOptions_; // The switch above the rows.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> optionsHeading_, rangesHeading_, resultsHeading_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> minimum_, maximum_;
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, ChoiceCount> choiceLabels_{};
    // Each choice's three tabs, one tab group.
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, ChoiceCount> choices_{};
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, ChoiceCount> choiceRules_{};
    // The records' mode's options and, in the same order, their rows (ShowModeOptions); the row nodes are
    // borrowed like the ones above.
    std::vector<ModeOptionDefinition> modeOptions_;
    std::vector<ModeOptionRow> modeOptionRows_;
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, RecordFilterValueRowCount> switches_{};
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, FieldCount> fields_{};
    RecordFilterDraft draft_;
    std::optional<std::size_t> paintedFocus_; // The field RefreshRows painted as focused.
    std::optional<RecordFilter> applied_;
    std::optional<std::string> error_;
    std::uint32_t height_{720};
    std::uint64_t revision_{};
};

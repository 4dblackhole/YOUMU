#pragma once
#include "PhantomCore.h"
#include "Mode/PlayOptions.h"
#include "Presentation/UiModal.h"
#include "Texts/TextCatalog.h"
#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <vector>

// Options that differ from a plain play, counted by group as the Play options badge shows them: scroll speed or
// unit, Accelerate, either pitch setting, JudgeLevel override, Mirror, Random, Ignore scroll effects, Metronome,
// a non-default HP gauge, and each of the current mode's options (`modeOptions`) away from its default.
[[nodiscard]] inline std::size_t ChangedPlayOptionCount(const PlayOptions &options,
                                                        std::span<const ModeOptionDefinition> modeOptions)
{
    const PlayOptions plain;
    const bool scroll = options.scrollUnit != plain.scrollUnit || options.scrollSpeed != plain.scrollSpeed;
    const bool rate = options.accelerateUnit != plain.accelerateUnit || options.accelerate != plain.accelerate;
    const bool pitch = options.preserveMusicPitch != plain.preserveMusicPitch ||
                       options.preserveHitSoundPitch != plain.preserveHitSoundPitch;
    const std::array changed{scroll, rate, pitch, options.judgeLevel.has_value(),
                             options.mirror, options.random.enabled, options.ignoreScrollEffects, options.metronome,
                             options.hpGauge != plain.hpGauge};
    const auto modeChanged = std::ranges::count_if(modeOptions, [&options](const ModeOptionDefinition &definition)
                                                   { return ModeOptionValue(options.modeOptions, definition) !=
                                                            definition.defaultValue; });
    return static_cast<std::size_t>(std::ranges::count(changed, true) + modeChanged);
}

// Play options (UI-02 flat modal): Difficulty, Layout and Assist columns. Edits apply when the panel closes
// (Done, Escape, Enter, F1); there is no cancel. Reset (or F2) restores PlayOptions{} in the edit.
class PlayOptionsPanel final
{
  public:
    // canvas: the host's, which releases the panel before the Canvas. texts, theme: the game client's (or a test's),
    // which outlive every view and so this panel. skin is read only here (the modal's icons). visuals may be null
    // (tests).
    PlayOptionsPanel(PhantomCore::Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                     const UiTheme &theme, PhantomCore::ScreenVisual2DManager *visuals = nullptr);
    PlayOptionsPanel(const PlayOptionsPanel &) = delete;
    PlayOptionsPanel &operator=(const PlayOptionsPanel &) = delete;
    // modeOptions: the current mode's own options (IPlayGameMode::OptionDefinitions), shown as rows of value tabs
    // under the Assist switches.
    void Open(const PlayOptions &options, std::vector<ModeOptionDefinition> modeOptions);
    // Done/Esc validates and publishes the edited options.
    void Close();
    // Lifetime cleanup does not publish unfinished input.
    void Dismiss() noexcept;
    void SetViewport(std::uint32_t height);
    void RefreshTexts();
    [[nodiscard]] bool IsVisible() const noexcept { return modal_.IsVisible(); }
    bool ProcessAction(const PhantomCore::Action &action);
    // keys: what a focused text field took in this Update (the Scene's keyboard router). F1 and F2 work even
    // while a field has the focus.
    void ProcessInput(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys);
    [[nodiscard]] std::optional<PlayOptions> TakeApplied();
    // The text field a failed Done asks the Scene to focus (with its text selected), once.
    [[nodiscard]] std::optional<PhantomCore::NodeId> TakeFocusRequest();

  private:
    enum Field : std::size_t { Speed, Rate, Judge, Seed, Probability, FieldCount };
    enum Flag : std::size_t { Mirror, Random, IgnoreScroll, Metronome, MusicPitch, HitPitch, OverrideJudge, FlagCount };
    struct SwitchRow
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> row, label, toggle, rule;
    };
    // One mode option: its label and range text, then one tab per value from minimum to maximum.
    struct ModeOptionRow
    {
        ModeOptionDefinition definition;
        // Under the dialog body; RemoveModeOptionRows ends these borrows before it removes the nodes.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> label, range;
        // The value tabs (minimum..maximum), one tab group.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> tabs;
    };
    // Replaces the mode option rows when the mode's definitions differ from the shown ones.
    void ShowModeOptions(std::vector<ModeOptionDefinition> modeOptions);
    void RemoveModeOptionRows() noexcept;
    void Layout();
    float LayoutDifficulty(float height);
    float LayoutLayoutColumn(float height);
    void LayoutAssist(float height);
    void PlaceSwitchRow(Flag flag, float left, float top, float width, float height);
    void ShowNumbers();
    void SynchronizeText();
    [[nodiscard]] bool AnyFieldFocused();
    void RefreshValues();
    void Reset();
    // A tab group or a switch reports its own change (SelectionChanged, ValueCommitted); true when one of ours did.
    bool ProcessChoice(const PhantomCore::Action &action);
    // Flips a flag and shows it: a click on its row or a turn of its switch.
    void ToggleFlag(std::size_t index);
    void SetFlag(Flag flag, bool value);
    bool &FlagValue(Flag flag);
    [[nodiscard]] float ColumnHeight(std::size_t column) const noexcept;
    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::ImageLease rateMoreImage_; // The + icon's image; declared before modal_, whose nodes draw it.
    UiModal modal_;
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    // These node pointers (to flags_) borrow nodes of the Canvas, which owns them.
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 3> headings_{};
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 2> columnRules_{};
    // The x / BPM tab groups of the scroll speed and of accelerate.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> unitTabs_, rateUnitTabs_;
    // The x / BPM tabs keep the mockup's measured widths (13px Nunito 800); mode option tabs are fixed squares.
    static constexpr std::array<float, 2> UnitTabWidths{11.3F, 33.1F};
    static constexpr float UnitTabGap = 16, ModeTabWidth = 28, ModeTabGap = 8;
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 2> subRules_{};
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> rateRange_, rateMore_, rateMoreIcon_, judgeUnit_, probabilityUnit_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> gaugeLabel_, gaugeClear_, gauge_;
    // The current mode's options (ShowModeOptions); their nodes are borrowed like the ones above.
    std::vector<ModeOptionRow> modeOptionRows_;
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, FieldCount> labels_{}, fields_{};
    std::array<std::wstring, FieldCount> numbers_;
    std::array<SwitchRow, FlagCount> flags_{};
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PlayOptions draft_;
    std::optional<PlayOptions> applied_;
    std::optional<PhantomCore::NodeId> focusRequest_;
    // The field whose value was refused and why (ASCII numeric or domain text), until the next open or reset.
    struct InvalidValue
    {
        Field field;
        std::string reason;
    };
    std::optional<InvalidValue> invalid_;
    // Whether the refused value is a random detail, which then stays shown so it can be repaired.
    [[nodiscard]] bool RandomValueInvalid() const noexcept
    {
        return invalid_ && (invalid_->field == Seed || invalid_->field == Probability);
    }
    std::uint32_t height_{720};
    bool rateExpanded_{}, overrideJudge_{};
};

#pragma once
#include "PhantomCore.h"
#include "Mode/PlayOptions.h"
#include "Presentation/ExportProgressView.h"
#include "Presentation/UiModal.h"
#include "Texts/TextCatalog.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// Options that differ from a plain play, counted by group as the Play options badge shows them: scroll speed or
// unit, Accelerate, either pitch setting, JudgeLevel override, Mirror, Random, NSV (ignore scroll effects),
// Metronome, a non-default HP gauge, Auto, and each of the current mode's options (`modeOptions`) away from its default.
[[nodiscard]] inline std::size_t ChangedPlayOptionCount(const PlayOptionValues &options,
                                                        std::span<const ModeOptionDefinition> modeOptions)
{
    const PlayOptionValues plain;
    const bool scroll = options.scrollUnit != plain.scrollUnit || options.scrollSpeed != plain.scrollSpeed;
    const bool rate = options.accelerateUnit != plain.accelerateUnit || options.accelerate != plain.accelerate;
    const bool pitch = options.preserveMusicPitch != plain.preserveMusicPitch ||
                       options.preserveHitSoundPitch != plain.preserveHitSoundPitch;
    const std::array changed{scroll, rate, pitch, options.judgeLevel.has_value(),
                             options.mirror, options.random.enabled, options.ignoreScrollEffects, options.metronome,
                             options.hpGauge != plain.hpGauge, options.autoPlay};
    const auto modeChanged = std::ranges::count_if(modeOptions, [&options](const ModeOptionDefinition &definition)
                                                   { return ModeOptionValue(options.modeOptions, definition) !=
                                                            definition.defaultValue; });
    return static_cast<std::size_t>(std::ranges::count(changed, true) + modeChanged);
}

// What Play options opens for: the mode the song selection names (the second tab's name and its own options) and the
// selected chart's base BPM, which turns a multiplier into a BPM and back; none without a selected chart.
struct PlayOptionsSubject
{
    std::string mode;
    std::vector<ModeOptionDefinition> modeOptions;
    std::optional<double> baseBpm;
    // Whether the mode can play itself; without it the Auto switch stays off and takes no input.
    bool canAutoPlay{};
    // Whether a chart is selected whose auto play can be made an MP4.
    bool canExportAuto{};
};

// Play options (UI-02 flat modal, Docs/Features/Gameplay/PlayOptions.md): a General tab with the options of every
// mode and a tab named after the selected mode with its own options, each a fixed-height pane of cards in two
// columns. Numbers are number boxes (drag, click to type, wheel). Edits apply when the panel closes (Done, Escape,
// Enter, F1); there is no cancel. Reset (or F2) restores ChosenPlayOptions{} in the edit.
class PlayOptionsPanel final
{
  public:
    enum class Pane : std::uint8_t
    {
        General,
        Mode,
    };
    // canvas: the host's, which releases the panel before the Canvas. texts, theme: the game client's (or a test's),
    // which outlive every view and so this panel. skin is read only here (the icons). visuals may be null (tests).
    PlayOptionsPanel(PhantomCore::Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                     const UiTheme &theme, PhantomCore::ScreenVisual2DManager *visuals = nullptr);
    PlayOptionsPanel(const PlayOptionsPanel &) = delete;
    PlayOptionsPanel &operator=(const PlayOptionsPanel &) = delete;
    // Opens on the General tab with these options for this subject.
    void Open(const ChosenPlayOptions &options, PlayOptionsSubject subject);
    // Done/Esc validates and publishes the edited options.
    void Close();
    // Lifetime cleanup does not publish unfinished input.
    void Dismiss() noexcept;
    void SetViewport(std::uint32_t height);
    void RefreshTexts();
    [[nodiscard]] bool IsVisible() const noexcept { return modal_.IsVisible(); }
    [[nodiscard]] Pane ShownPane() const noexcept { return pane_; }
    // Grows when controls of the panel are placed, filled, shown or hidden other than by the player's input: another one
    // may then be under a pointer that does not move.
    [[nodiscard]] std::uint64_t Revision() const noexcept { return revision_; }
    bool ProcessAction(const PhantomCore::Action &action);
    // keys: what a focused text field or number box took in this Update (the Scene's keyboard router). F1 and F2 work
    // even while one has the focus.
    void ProcessInput(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys);
    [[nodiscard]] std::optional<ChosenPlayOptions> TakeApplied();
    // The options as they are edited now, once after the Auto card's export button was pressed; the panel stays open. A
    // seed Done would refuse is refused here too.
    [[nodiscard]] std::optional<ChosenPlayOptions> TakeExport();
    // Whether the export's cancel button was pressed, once.
    [[nodiscard]] bool TakeExportCancel() noexcept { return std::exchange(exportCancelled_, false); }
    // How far the MP4 is (0..1), in the export button's place; the button without one.
    void ShowExport(std::optional<double> progress);
    // The seed field a failed Done asks the Scene to focus (with its text selected), once.
    [[nodiscard]] std::optional<PhantomCore::NodeId> TakeFocusRequest();

  private:
    // The BPM / x tabs keep the design's measured widths (13px Nunito 800); a mode option's value tabs share its
    // card's width ModeTabGap apart. Number boxes are BoxWidth wide.
    static constexpr std::array<float, 2> UnitTabWidths{33.1F, 11.3F};
    static constexpr float UnitTabGap = 16, ModeTabGap = 8, BoxWidth = 72;
    enum Box : std::size_t { Speed, Rate, Judge, Probability, BoxCount };
    enum Flag : std::size_t { Mirror, Random, Nsv, Metronome, MusicPitch, HitPitch, OverrideJudge, AutoPlay, FlagCount };
    enum Card : std::size_t
    {
        SpeedCard,
        RateCard,
        JudgeCard,
        HpCard,
        MetronomeCard,
        MirrorCard,
        RandomCard,
        AutoPlayCard,
        CardCount
    };
    // A card: its fill and frame lines, its icon and, for a card that is not a switch, its name.
    struct CardNodes
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> fill, icon, name;
        std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 4> edges{};
    };
    // A switch with its name; the row (a button over both) turns it.
    struct SwitchRow
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> row, label, toggle;
    };
    // One mode option: a card with its name and one tab per value from minimum to maximum.
    struct ModeOptionCard
    {
        ModeOptionDefinition definition;
        // Under the dialog body; RemoveModeOptionCards ends these borrows before it removes the nodes.
        CardNodes card;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> tabs;
    };
    // leases keeps the icon's image while the card's nodes draw it.
    [[nodiscard]] CardNodes CreateCard(const std::string &name, const wchar_t *icon,
                                       std::vector<PhantomCore::ImageLease> &leases);
    void PlaceCard(const CardNodes &card, PhantomCore::Rect topLeftBounds, bool shown);
    // Replaces the mode option cards when the mode's definitions differ from the shown ones.
    void ShowModeOptions(std::vector<ModeOptionDefinition> modeOptions);
    void RemoveModeOptionCards() noexcept;
    void Layout();
    void LayoutNavigation();
    void LayoutGeneral(bool shown);
    void LayoutMode(bool shown);
    // A card's name, icon and right control on one line (the line is the card's top inside its padding).
    void PlaceTitle(const CardNodes &card, PhantomCore::Rect cardBounds, bool shown);
    void PlaceSwitchRow(Flag flag, PhantomCore::Rect topLeftBounds, float labelWidth, bool shown);
    void PlaceBox(Box box, PhantomCore::Rect topLeftBounds, bool shown);
    // The number box's range and places for its unit (Speed, Rate) or its option.
    void ShowBoxRanges();
    // The value each number box holds, typed text taken as Enter would.
    [[nodiscard]] double BoxValue(Box box) const;
    // The box's value when the player changed it (touched_, or typing now); none for a box left as it opened.
    [[nodiscard]] std::optional<double> ChangedValue(Box box) const;
    // Turns the speed or Accelerate between a multiplier and a BPM through the base BPM (none without a chart).
    void ChangeUnit(Box box, PlayOptions::ScrollUnit unit);
    void RefreshValues();
    void RefreshAlternates();
    // The options the controls hold; none while the seed's text is no number, which it then shows and asks
    // to repair. An empty field leaves the seed open.
    [[nodiscard]] std::optional<ChosenPlayOptions> Edited();
    void Reset();
    void ShowPane(Pane pane);
    void CreateExport();
    // A tab group, a switch or a number box reports its own change; true when one of ours did.
    bool ProcessChoice(const PhantomCore::Action &action);
    // Flips a flag and shows it: a click on its row or a turn of its switch.
    void ToggleFlag(std::size_t index);
    bool &FlagValue(Flag flag);
    // Whether a flag's switch shows on. A Pitch switch is on when the pitch follows Accelerate, the opposite of its
    // saved preserve value (PlayOptions::preserveMusicPitch, preserveHitSoundPitch), and one out of reach shows off;
    // the others show their value.
    [[nodiscard]] bool SwitchOn(Flag flag);
    // Whether a flag's switch takes input: Auto only in a mode that can play itself.
    [[nodiscard]] bool SwitchReachable(Flag flag) const noexcept { return flag != AutoPlay || subject_.canAutoPlay; }
    [[nodiscard]] PlayOptions::ScrollUnit &UnitOf(Box box);
    [[nodiscard]] double &ValueOf(Box box);

    PhantomCore::Borrowed<const UiTheme> theme_;
    // The skin icons' images; declared before modal_, whose nodes draw them.
    std::vector<PhantomCore::ImageLease> icons_;
    // The mode option cards' icons, released with the cards (RemoveModeOptionCards).
    std::vector<PhantomCore::ImageLease> modeOptionIcons_;
    UiModal modal_;
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    // These node pointers borrow nodes of the Canvas (under the dialog body), which owns them.
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 2> navTabs_{}, navIcons_{}, navLabels_{};
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> navRule_, pitchLabel_, seedLabel_, seed_, gauge_;
    // The BPM / x tab groups of the speed and of Accelerate.
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 2> unitTabs_{};
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, BoxCount> boxes_{};
    // The field line under each box, as the options drawer draws it (ui_form::AddFieldLine).
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, BoxCount> boxLines_{};
    // The value in the other unit beside the speed and Accelerate boxes ("x1.20", "156 BPM").
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 2> alternates_{};
    std::array<CardNodes, CardCount> cards_{};
    std::array<SwitchRow, FlagCount> flags_{};
    // The Auto card's export button and, in its place, how far the MP4 is; both under exportArea_, above the card's row.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> exportArea_, export_;
    ExportProgressView exportView_;
    std::optional<double> exportProgress_;
    // The current mode's options (ShowModeOptions); their nodes are borrowed like the ones above.
    std::vector<ModeOptionCard> modeOptionCards_;
    PlayOptionsSubject subject_;
    ChosenPlayOptions draft_;
    std::optional<ChosenPlayOptions> applied_, exported_;
    bool exportCancelled_{};
    std::optional<PhantomCore::NodeId> focusRequest_;
    // Whether Done refused the seed, until the next open or reset.
    bool invalidSeed_{};
    // The seed takes input while Random is on, and while a refused seed waits to be repaired.
    [[nodiscard]] bool SeedReachable() const noexcept { return draft_.random.enabled || invalidSeed_; }
    std::uint32_t height_{720};
    Pane pane_{Pane::General};
    std::uint64_t revision_{};
    bool overrideJudge_{};
    // The boxes the player moved, stepped or that took a unit change since the panel opened or reset.
    std::array<bool, BoxCount> touched_{};
};

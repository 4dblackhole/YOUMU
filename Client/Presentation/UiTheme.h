#pragma once
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"

#include <array>
#include <cstdint>
#include <vector>

class SkinSetSelection;

// How long, in seconds, the pointer stays on something before it answers. The engine measures the stays and has no times
// of its own.
namespace ui_dwell
{
    // A hint appears after HintSeconds; within NextHintWithinSeconds of one that went, the next takes NextHintSeconds.
    inline constexpr double HintSeconds = 0.5, NextHintSeconds = 0.06, NextHintWithinSeconds = 0.3;
    // The options drawer's rail expands to its section names.
    inline constexpr double RailExpandSeconds = 0.3;
} // namespace ui_dwell

// Every engine control style of the Client, made from the colours (UiColors) and faces (UiFonts), so a control of a
// kind looks the same on every screen and a colour changes in one place. Skin parts (the slanted button shape, slider
// pictures) go into the styles that use them when the game refreshes the theme from the skin; without a skin (tests)
// or without a part every style is colours. The game client (YOUMUGame) owns one as a value member after its UiFonts,
// refreshes it when the skin changes and lends it by const reference like the fonts; tests make their own. Screens
// make controls through UiKit, which takes the styles from here; a screen's own layout sizes stay in the screen.
class UiTheme final
{
  public:
    // A scrollbar's look and the thickness of its grab strip.
    struct ScrollbarLook
    {
        PhantomCore::ScrollbarStyle style;
        float thickness{};
    };

    // fonts: borrowed for the theme's whole life (the game client declares the theme after its fonts).
    explicit UiTheme(const UiFonts &fonts);
    UiTheme(const UiTheme &) = delete;
    UiTheme &operator=(const UiTheme &) = delete;

    // Fills the styles' skin parts from skin, registering their images in visuals (both borrowed for the call); a part
    // the skin lacks leaves its colours. Revision then counts up: a screen that lives through a skin change shows the
    // new styles when it sees it.
    void Refresh(const SkinSetSelection &skin, PhantomCore::ScreenVisual2DManager &visuals);
    // Ends the leases of the skin images; the game client calls it as it shuts down, before the screen manager does.
    void ReleaseImages() noexcept;
    [[nodiscard]] std::uint64_t Revision() const noexcept { return revision_; }

    // The faces of what has no control style yet (labels and captions).
    [[nodiscard]] const UiFonts &Fonts() const noexcept { return *fonts_; }
    // The song search field.
    [[nodiscard]] const PhantomCore::TextFieldStyle &SearchField() const noexcept { return searchField_; }
    // A field of a panel or dialog form; a number field draws the Barlow number face.
    [[nodiscard]] const PhantomCore::TextFieldStyle &FormField(bool number) const noexcept;
    // An inline field of the chart editor.
    [[nodiscard]] const PhantomCore::TextFieldStyle &EditorField(bool number) const noexcept;
    // What every number field takes: digits, '.' and '-', up to a 64-bit seed's length and a little more.
    [[nodiscard]] const PhantomCore::TextFieldRules &NumberRules() const noexcept { return numberRules_; }
    [[nodiscard]] const ScrollbarLook &Scrollbar(PhantomCore::ScrollAxis axis) const noexcept;
    // Drop-downs: one list look, three values. A form's (options, filters, Play options), a compact one (sort and
    // record selectors) and the footer's mode selector.
    [[nodiscard]] const PhantomCore::DropdownStyle &FormDropdown() const noexcept { return formDropdown_; }
    [[nodiscard]] const PhantomCore::DropdownStyle &CompactDropdown() const noexcept { return compactDropdown_; }
    [[nodiscard]] const PhantomCore::DropdownStyle &ModeDropdown() const noexcept { return modeDropdown_; }
    // Buttons of panels and dialogs: the slanted cobalt primary action (the skin's Buttons.Slant shape, a box without
    // it), the white secondary one and the clear ghost (reset, close; it takes an icon through UiKit::IconButton).
    [[nodiscard]] const PhantomCore::ButtonStyle &PrimaryButton() const noexcept { return primaryButton_; }
    [[nodiscard]] const PhantomCore::ButtonStyle &SecondaryButton() const noexcept { return secondaryButton_; }
    [[nodiscard]] const PhantomCore::ButtonStyle &GhostButton() const noexcept { return ghostButton_; }
    [[nodiscard]] const PhantomCore::SwitchStyle &Switch() const noexcept { return switch_; }
    // A switch that names its row (the song and record filters): the track first, its caption after it; the whole row
    // turns it. Its caption keeps the ink while the switch is disabled (a row without a value).
    [[nodiscard]] const PhantomCore::SwitchStyle &RowSwitch() const noexcept { return rowSwitch_; }
    // Underline tabs: a form's (13px) and a compact one (12px, the record filter).
    [[nodiscard]] const PhantomCore::TabStyle &FormTabs() const noexcept { return formTabs_; }
    [[nodiscard]] const PhantomCore::TabStyle &CompactTabs() const noexcept { return compactTabs_; }
    // The options drawer's percent sliders: a cobalt fill and navy knob (or the skin's Options Slider pictures), the
    // percentage after the track.
    [[nodiscard]] const PhantomCore::SliderStyle &PercentSlider() const noexcept { return percentSlider_; }
    // Hints: a navy plate with white text and key chips in the Barlow number face.
    [[nodiscard]] const PhantomCore::TooltipStyle &Tooltip() const noexcept { return tooltip_; }
    // The right-click menu: a navy plate of white rows, the pointed row in cobalt.
    [[nodiscard]] const PhantomCore::PopupMenuStyle &ContextMenu() const noexcept { return contextMenu_; }
    // Every dialog and alert: a navy scrim; a panel scales down only where it does not fit the screen.
    [[nodiscard]] const PhantomCore::ModalStyle &Dialog() const noexcept { return dialog_; }
    // The chart editor's shell: the menu bar's File and Edit and their light menus (the key at each item's right end),
    // the tabs, Back and Save (the skin's Buttons.SlantRight / SlantLeft shapes tinted, boxes without them) and the
    // beat division slider (the skin's Editor Division pictures, colours by default).
    struct EditorLooks
    {
        PhantomCore::ButtonStyle menuButton;
        PhantomCore::PopupMenuStyle menu;
        PhantomCore::TabStyle tabs;
        PhantomCore::ButtonStyle back, save;
        PhantomCore::SliderStyle division;
        // The bars: the navy menu bar, the footer's light fill, the bars' rules, and the cover that dims them under a
        // dialog drawn on the editor's surface.
        PhantomCore::Color menuBar, footer, rule, cover;
        // The menu bar's names: title, · artist, [difficulty], the mode badge and the New badge with their fills, and
        // the unsaved dot.
        PhantomCore::ControlTextStyle title, artist, pattern, mode, newLabel;
        PhantomCore::Color modeBadge, newBadge, unsaved;
        // The status line's errors.
        PhantomCore::ControlTextStyle status;
        // The band a save shows: its fill, "Saved" and the file's name.
        PhantomCore::Color savedBand;
        PhantomCore::ControlTextStyle savedTitle, savedFile;
        // An inline field's white box and its underline, and the box of a field that takes no typing.
        PhantomCore::Color fieldFill, fieldUnderline, fieldDisabled;
        // A mode's form label when it names no look of its own.
        PhantomCore::ControlTextStyle formLabel;
        // A form's switch: the whole row, its caption before the track.
        PhantomCore::SwitchStyle formSwitch;
        // The Audio tab's tool row: the range and offset steps, the shown range and the Offset caption.
        PhantomCore::ButtonStyle audioStep;
        PhantomCore::ControlTextStyle audioWindow, audioCaption;
    };
    [[nodiscard]] const EditorLooks &Editor() const noexcept { return editor_; }
    // The Compose screen of the chart editor (editor_layout places it).
    struct ComposeLooks
    {
        // The tools: the Beat row (its caption, the division, the 1/ before the field), the selection's range and a
        // button off and on (Line break, the Inspector's).
        PhantomCore::ControlTextStyle beatCaption, beatValue, beatPrefix, selection;
        PhantomCore::ButtonStyle toggle, toggleOn;
        // An effect row's head: the whole row as a button, lit while it is the chosen one, its caption, its value, the
        // chosen row's mark and the rule under each; the cursor's position over the heads.
        PhantomCore::ButtonStyle headRow, headRowChosen;
        PhantomCore::ControlTextStyle headCaption, headValue, rulerPosition;
        PhantomCore::Color headMark;
        // The rules between the effect rows (EDIT-01.23), across the heads and the graph: colour and thickness.
        PhantomCore::Color rowRule;
        float rowRuleWidth{};
        // The zones' colours (Syncopation, Highlight, bar lines) and a zone's square while it is off.
        std::array<PhantomCore::Color, 3> zoneColors;
        PhantomCore::Color zoneOff;
        // A bundle row's target line (Speed, Zones), and a line's name in the head.
        PhantomCore::Color bundleTarget;
        PhantomCore::ControlTextStyle headLine;
        // An effect row's grip dots, and the row as it follows the pointer while it is moved: its fill and its edge.
        PhantomCore::Color headGrip, headGhost, headGhostEdge;
        // Laid over the moved row's own head while it moves, so that head shows faint (30%).
        PhantomCore::Color headMoved;
        // The divider's grip under Preview and the ring round it; hovered it is brand, dragged sun with a sun line.
        PhantomCore::Color splitGrip, splitRing;
        // The Inspector: a row's caption, one of a few options, a small switch, Delete, and an Exclude preset that is
        // on.
        PhantomCore::ControlTextStyle panelCaption;
        PhantomCore::TabStyle segments;
        PhantomCore::SwitchStyle panelSwitch;
        PhantomCore::ButtonStyle remove, excludeOn;
        // Each kind of change's colour: its mark in the list, its tick on the strip and the timeline, its curve. The
        // buses and the audio effects in their rows' orders; the zones are zoneColors.
        struct KindColors
        {
            PhantomCore::Color bpm, length, delay, scroll, note, overall, don, kat;
            std::array<PhantomCore::Color, 3> buses, audioEffects;
        };
        KindColors kinds;
    };
    [[nodiscard]] const ComposeLooks &Compose() const noexcept { return compose_; }
    // The chart editor's transport row: the Compose view tabs, play and pause and the jumps to the first and the last
    // note (the skin's icons), the playback rate's steps and value (cobalt over a gold line once it is not 1.00x), the
    // metronome (its caption, then a small track), the timeline (the skin's Editor Timeline pictures; the thumb by
    // default) and the length after it.
    struct TransportLooks
    {
        PhantomCore::Color fill;
        PhantomCore::TabStyle views;
        PhantomCore::ButtonStyle play, pause, firstNote, lastNote, rateStep, rate, changedRate;
        PhantomCore::SwitchStyle metronome;
        PhantomCore::SliderStyle timeline;
        PhantomCore::ControlTextStyle length;
    };
    [[nodiscard]] const TransportLooks &Transport() const noexcept { return transport_; }
    // The replay's strip at the bottom of the play screen: Back, the transport and the playback rate look like the
    // editor's; the bar is the play screen's progress bar (the skin's InGame Progress pictures), higher.
    struct ReplayLooks
    {
        PhantomCore::ButtonStyle back, play, pause, jump, rateStep, rate, changedRate;
        PhantomCore::SliderStyle bar;
        PhantomCore::ControlTextStyle time;
        PhantomCore::Color strip, rule;
        // Where the original play paused (a flag with two bars) and where it moved its clock (a bracket).
        PhantomCore::Color flag, flagBars, bracket;
        // The slanted plate at the top left that names what plays.
        PhantomCore::ControlFill tag;
        PhantomCore::ControlTextStyle tagText;
    };
    [[nodiscard]] const ReplayLooks &Replay() const noexcept { return replay_; }
    // An alert's plain button (the secondary one over an underline that turns cobalt while pointed) and its
    // irreversible action (Discard: the same in red).
    [[nodiscard]] const PhantomCore::ButtonStyle &AlertButton() const noexcept { return alertButton_; }
    [[nodiscard]] const PhantomCore::ButtonStyle &DangerButton() const noexcept { return dangerButton_; }

  private:
    struct FieldPair
    {
        PhantomCore::TextFieldStyle text;
        PhantomCore::TextFieldStyle number;
    };

    PhantomCore::Borrowed<const UiFonts> fonts_;
    const PhantomCore::TextFieldStyle searchField_;
    const FieldPair formField_;
    const FieldPair editorField_;
    const PhantomCore::TextFieldRules numberRules_;
    const ScrollbarLook verticalScrollbar_;
    const ScrollbarLook horizontalScrollbar_;
    const PhantomCore::DropdownStyle formDropdown_;
    const PhantomCore::DropdownStyle compactDropdown_;
    const PhantomCore::DropdownStyle modeDropdown_;
    // Filled again from the skin by Refresh.
    PhantomCore::ButtonStyle primaryButton_;
    const PhantomCore::ButtonStyle secondaryButton_;
    const PhantomCore::ButtonStyle ghostButton_;
    const PhantomCore::SwitchStyle switch_;
    const PhantomCore::SwitchStyle rowSwitch_;
    const PhantomCore::TabStyle formTabs_;
    const PhantomCore::TabStyle compactTabs_;
    // Filled again from the skin by Refresh.
    PhantomCore::SliderStyle percentSlider_;
    const PhantomCore::TooltipStyle tooltip_;
    const PhantomCore::PopupMenuStyle contextMenu_;
    const PhantomCore::ModalStyle dialog_;
    const PhantomCore::ButtonStyle alertButton_;
    const PhantomCore::ButtonStyle dangerButton_;
    // Filled again from the skin by Refresh.
    EditorLooks editor_;
    ComposeLooks compose_;
    TransportLooks transport_;
    ReplayLooks replay_;
    // The skin images the styles name: the last Refresh's, and the one before it, which screens may still draw until
    // they see the new revision (the next frame).
    std::vector<PhantomCore::ImageLease> images_, previousImages_;
    std::uint64_t revision_{};

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

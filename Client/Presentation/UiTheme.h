#pragma once
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"

// Every engine control style of the Client, made once from the colours (UiColors) and faces (UiFonts), so a control
// of a kind looks the same on every screen and a colour changes in one place. The game client (YOUMUGame) owns one
// as a value member after its UiFonts and lends it by const reference like the fonts; tests make their own. Screens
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

    // The faces of what has no control style yet (labels and captions).
    [[nodiscard]] const UiFonts &Fonts() const noexcept { return fonts_; }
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
    // Buttons of panels and dialogs: the slanted cobalt primary action, the white secondary one and the clear
    // ghost (reset, close; it takes an icon through UiKit::IconButton).
    [[nodiscard]] const PhantomCore::ButtonStyle &PrimaryButton() const noexcept { return primaryButton_; }
    [[nodiscard]] const PhantomCore::ButtonStyle &SecondaryButton() const noexcept { return secondaryButton_; }
    [[nodiscard]] const PhantomCore::ButtonStyle &GhostButton() const noexcept { return ghostButton_; }
    [[nodiscard]] const PhantomCore::SwitchStyle &Switch() const noexcept { return switch_; }
    // Underline tabs: a form's (13px) and a compact one (12px, the record filter).
    [[nodiscard]] const PhantomCore::TabStyle &FormTabs() const noexcept { return formTabs_; }
    [[nodiscard]] const PhantomCore::TabStyle &CompactTabs() const noexcept { return compactTabs_; }
    // The options drawer's 0..100% sliders: a cobalt fill and navy knob, the percentage after the track.
    [[nodiscard]] const PhantomCore::SliderStyle &PercentSlider() const noexcept { return percentSlider_; }
    // Hints: a navy plate with white text and key chips in the Barlow number face.
    [[nodiscard]] const PhantomCore::TooltipStyle &Tooltip() const noexcept { return tooltip_; }
    // The right-click menu: a navy plate of white rows, the pointed row in cobalt.
    [[nodiscard]] const PhantomCore::PopupMenuStyle &ContextMenu() const noexcept { return contextMenu_; }
    // Every dialog and alert: a navy scrim; a panel scales down only where it does not fit the screen.
    [[nodiscard]] const PhantomCore::ModalStyle &Dialog() const noexcept { return dialog_; }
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

    const UiFonts &fonts_;
    const PhantomCore::TextFieldStyle searchField_;
    const FieldPair formField_;
    const FieldPair editorField_;
    const PhantomCore::TextFieldRules numberRules_;
    const ScrollbarLook verticalScrollbar_;
    const ScrollbarLook horizontalScrollbar_;
    const PhantomCore::DropdownStyle formDropdown_;
    const PhantomCore::DropdownStyle compactDropdown_;
    const PhantomCore::DropdownStyle modeDropdown_;
    const PhantomCore::ButtonStyle primaryButton_;
    const PhantomCore::ButtonStyle secondaryButton_;
    const PhantomCore::ButtonStyle ghostButton_;
    const PhantomCore::SwitchStyle switch_;
    const PhantomCore::TabStyle formTabs_;
    const PhantomCore::TabStyle compactTabs_;
    const PhantomCore::SliderStyle percentSlider_;
    const PhantomCore::TooltipStyle tooltip_;
    const PhantomCore::PopupMenuStyle contextMenu_;
    const PhantomCore::ModalStyle dialog_;
    const PhantomCore::ButtonStyle alertButton_;
    const PhantomCore::ButtonStyle dangerButton_;
};

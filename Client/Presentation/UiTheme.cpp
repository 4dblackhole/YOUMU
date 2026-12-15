#include "Presentation/UiTheme.h"
#include "App/SkinSetSelection.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiColors.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace PhantomCore;

namespace
{
    namespace theme = ui_colors::theme;

    // How a field's text sits in it. The box around the field is the panel's own drawing.
    struct FieldText
    {
        float size{};
        // A text field's weight; a number field uses its number face's own weight.
        std::uint16_t weight{400};
        // Room between the field's edges and its text.
        float padding{};
    };

    constexpr FieldText SearchText{14, 600, 0};
    constexpr FieldText FormText{14, 400, 12};
    constexpr FieldText FormNumber{15, 400, 12};
    // An editor field fills its box, so a press anywhere in it takes the keyboard; the text sits inset.
    constexpr FieldText EditorText{15, 600, 6};

    // The selection is a light cobalt wash under the ink.
    constexpr float SelectionAlpha = .28F;
    constexpr std::uint16_t NumberWeight = 500;
    constexpr std::u32string_view NumberCharacters = U"0123456789.-";
    constexpr std::size_t NumberLength = 24;

    // Every scrolling list: a flat cobalt bar over a faint rail, half the grab strip wide, no arrows or rounded
    // ends. It darkens under the pointer and turns solid while held.
    constexpr Color Cobalt{0.122F, 0.298F, 0.6F, 1.0F};
    constexpr float RailAlpha = .07F, ThumbAlpha = .42F, ThumbHoveredAlpha = .62F;
    constexpr float VerticalGrab = 12, HorizontalGrab = 8, MinimumThumb = 32;

    // Drop-downs: 34-unit rows, eight and a half in view, a white list with a cobalt edge line toward the box, the
    // chosen item bold cobalt with a check, the pointed one a light cobalt wash with a bar at its left.
    struct DropdownValue
    {
        float size{};
        std::uint16_t weight{};
        Color color{};
    };
    constexpr DropdownValue FormValue{14, 600, theme::Ink};
    constexpr DropdownValue CompactValue{13, 600, theme::Ink};
    constexpr DropdownValue ModeValue{16, 900, theme::BrandText};
    constexpr float ListTextSize = 14;
    constexpr std::uint16_t ListWeight = 600, ChosenWeight = 800;
    // The empty list's one row; a muted box value keeps the engine's colour (DropdownStyle::mutedValue).
    constexpr Color EmptyRow{0.294F, 0.380F, 0.518F, 1.0F};
    constexpr float ActiveAlpha = .09F;

    // Brand and Cobalt are opaque: their faded alpha is the opacity itself.
    using ui_colors::Faded;

    [[nodiscard]] TextFieldStyle FieldCommon(const FieldText &text)
    {
        TextFieldStyle style;
        style.text.size = text.size;
        style.text.color = theme::Ink;
        style.placeholderColor = theme::Caption;
        style.caretColor = theme::Ink;
        style.selectionColor = Faded(theme::Brand, SelectionAlpha);
        style.compositionUnderlineColor = theme::Ink;
        style.frame = StateColors::Solid({0, 0, 0, 0});
        style.cornerRadius = 0;
        style.horizontalPadding = text.padding;
        return style;
    }

    // A text field takes Nunito or Noto Sans KR by its text, as every label does.
    [[nodiscard]] TextFieldStyle MakeTextField(const UiFonts &fonts, const FieldText &text)
    {
        TextFieldStyle style = FieldCommon(text);
        style.text.weight = text.weight;
        style.text.fonts = fonts.TextSet();
        return style;
    }

    [[nodiscard]] TextFieldStyle MakeNumberField(const UiFonts &fonts, const FieldText &text)
    {
        TextFieldStyle style = FieldCommon(text);
        const auto face = fonts.Number(NumberWeight, false);
        style.text.fonts = {face.font, {}};
        style.text.weight = face.weight;
        return style;
    }

    [[nodiscard]] TextFieldRules MakeNumberRules()
    {
        TextFieldRules rules;
        rules.maxLength = NumberLength;
        rules.allowedCharacters = std::u32string(NumberCharacters);
        return rules;
    }

    [[nodiscard]] UiTheme::ScrollbarLook MakeScrollbar(const float grab)
    {
        UiTheme::ScrollbarLook look;
        look.style.rail = Faded(Cobalt, RailAlpha);
        look.style.thumb = StateColors::Solid(Faded(Cobalt, ThumbAlpha));
        look.style.thumb.hovered = Faded(Cobalt, ThumbHoveredAlpha);
        look.style.thumb.pressed = Cobalt;
        look.style.barRatio = 0.5F;
        look.style.minimumThumbLength = MinimumThumb;
        look.thickness = grab;
        return look;
    }
    [[nodiscard]] ControlTextStyle Text(const UiFonts &fonts, const float size, const std::uint16_t weight,
                                        const Color color)
    {
        return {fonts.TextSet(), size, weight, color};
    }

    [[nodiscard]] DropdownStyle MakeDropdown(const UiFonts &fonts, const DropdownValue &value,
                                             const UiTheme::ScrollbarLook &scrollbar)
    {
        DropdownStyle style;
        style.value = Text(fonts, value.size, value.weight, value.color);
        style.arrow = theme::Caption;
        style.openArrow = theme::Brand;
        PopupListStyle &list = style.list;
        list.panel = ui_colors::White;
        list.edge = theme::Brand;
        list.item = Text(fonts, ListTextSize, ListWeight, theme::Ink);
        list.chosenItem = Text(fonts, ListTextSize, ChosenWeight, theme::Brand);
        list.activeFill = Faded(Cobalt, ActiveAlpha);
        list.activeBar = theme::Brand;
        list.check = theme::Brand;
        list.empty = Text(fonts, ListTextSize, ListWeight, EmptyRow);
        list.scrollbar = scrollbar.style;
        list.scrollbarThickness = scrollbar.thickness;
        // The search over the box while the list is open: the value's face on a white box, from the value's place.
        list.search = MakeTextField(fonts, FieldText{value.size, value.weight, style.valueLeft});
        list.search.text.color = value.color;
        list.search.frame = StateColors::Solid(ui_colors::White);
        return style;
    }
    // Panel and dialog buttons: 14px heavy captions; the primary is a cobalt parallelogram cut 14 at each end.
    constexpr float ButtonTextSize = 14, GhostPadding = 17;
    constexpr std::uint16_t ButtonWeight = 800;
    constexpr Color PrimaryHover = ui_colors::Rgb(0x2A5DB4), SecondaryFill = ui_colors::Rgb(0xFFFFFF, .72F);
    constexpr Color PressedFill = ui_colors::Rgb(0xE6EEFC), GhostHover = ui_colors::Faded(ui_colors::theme::Brand,
                                                 .08F);
    constexpr Color GhostPressed = ui_colors::Faded(ui_colors::theme::Brand, .16F), ClearFill{1, 1, 1, 0};
    constexpr Color DisabledCaption{0.294F, 0.380F, 0.518F, 0.6F};
    constexpr Color SwitchOff = ui_colors::Rgb(0x7F97B0), DimKnob = ui_colors::Rgb(0xFFFFFF, .7F);
    constexpr float FormTabSize = 13, CompactTabSize = 12;
    constexpr std::uint16_t TabWeight = 800;
    constexpr Color SliderRail = ui_colors::Rgb(0xB5CFF5);
    constexpr float SliderValueSize = 15;
    constexpr std::uint16_t SliderValueWeight = 700;

    // Hints: 13px text (15px for a large one) on a navy plate; key chips 12px and colour bands 13px in the number face.
    constexpr std::uint16_t HintWeight = 600, HintNoteWeight = 500, KeyWeight = 700, JoinWeight = 600;
    constexpr float KeySize = 12, JoinSize = 11, BandSize = 13;
    constexpr std::uint16_t BandWeight = 800;
    constexpr Color HintNote = ui_colors::Rgb(0xFFFFFF, .66F), KeyFill = ui_colors::Rgb(0xFFFFFF, .14F);
    constexpr Color KeyLine = ui_colors::Rgb(0xFFFFFF, .26F), JoinColour = ui_colors::Rgb(0xFFFFFF, .55F);
    // The right-click menu: 200 wide, 30px rows of 13px text, a faint rule between groups.
    constexpr float MenuWidth = 200, MenuRow = 30, MenuPadding = 4, MenuTextSize = 13, MenuTextInset = 14;
    constexpr float MenuCorner = 4, MenuRuleGap = 9;
    // The menu keeps the face it has always had: Segoe UI, the language text face.
    constexpr std::wstring_view MenuFaceName = L"Segoe UI";
    constexpr std::uint16_t MenuWeight = 400;
    constexpr Color MenuRule = ui_colors::Rgb(0xFFFFFF, .2F);
    // On the menu's dark plate: a key at an item's right end like a hint's note, a disabled item fainter.
    constexpr Color MenuDetail = HintNote, MenuDisabled = ui_colors::Rgb(0xFFFFFF, .38F);
    // Dialogs: a navy scrim over the screen; a panel scales down only where it does not fit.
    constexpr Color DialogScrim = ui_colors::Faded(ui_colors::theme::BrandDeep, .42F);
    // The chart editor's shell (editor_layout places it): File, Edit and the tabs on the navy bar, the light menus,
    // the transport's 16px icons, its rate controls and metronome, the two sliders, Back and Save.
    constexpr float EditorMenuWidth = 248, EditorMenuRow = 34, EditorMenuPadding = 1, EditorMenuInset = 14;
    constexpr float EditorMenuTextSize = 14, EditorMenuKeySize = 12;
    constexpr std::uint16_t EditorMenuWeight = 600, EditorMenuButtonWeight = 700;
    constexpr Color EditorMenuText = ui_colors::Rgb(0xFFFFFF, .82F), EditorMenuHover = ui_colors::Rgb(0xFFFFFF, .1F);
    constexpr Color EditorMenuOpen = ui_colors::Rgb(0xFFFFFF, .14F), EditorMenuPointed = ui_colors::Rgb(0xE6EEFC);
    constexpr Color EditorMenuDisabled = ui_colors::Rgb(0x4B6184, .45F);
    constexpr float EditorTabSize = 14, EditorTabRule = 3;
    constexpr Color EditorTabText = ui_colors::Rgb(0xFFFFFF, .62F), EditorTabLocked = ui_colors::Rgb(0xFFFFFF, .22F);
    constexpr float BackTextSize = 16, BackPadding = 24, BackIconSize = 16, BackIconGap = 8;
    constexpr float SaveTextSize = 18, SavePadding = 16;
    constexpr std::uint16_t BackWeight = 800, SaveWeight = 900;
    constexpr Color BackHover = ui_colors::Rgb(0x1D3F7A), BackPressed = ui_colors::Rgb(0x0E2347);
    constexpr float TransportIconSize = 16, TransportPadding = 6;
    constexpr float RateStepSize = 14, RateValueSize = 14, RateLine = 3;
    constexpr float SmallSwitchWidth = 36, SmallSwitchHeight = 20, SmallSwitchKnob = 16;
    constexpr float SmallSwitchInset = 2, SmallSwitchCaption = 12, SmallSwitchGap = 8;
    constexpr Color SmallSwitchOff = ui_colors::Rgb(0x0F2A47, .2F);
    constexpr std::uint16_t RateWeight = 800;
    constexpr Color TimelineRail = ui_colors::Rgb(0x0F2A47, .14F);
    constexpr Color TimelineFill = ui_colors::Faded(theme::Brand, .55F);
    constexpr float TimelineRailHeight = 6, DivisionRailHeight = 4;
    // Without the skin's thumb the timeline's is a white bar of its size; the division's a cobalt one.
    constexpr PhantomCore::Size TimelineThumb{8, 26}, DivisionThumb{6, 18};
    constexpr float ReplayBackTextSize = 16, ReplayBackIconSize = 18, ReplayBackPadding = 24;
    constexpr float ReplayTextSize = 16, ReplayTimeSize = 12;
    constexpr float ReplayRailHeight = 8, ReplayIconSize = 20, ReplayIconPadding = 12;
    constexpr float ReplayRateStepSize = 16, ReplayRateValueSize = 17;
    // The progress bar's marker is drawn for 1080p.
    constexpr float ProgressMarkerScale = 2.0F / 3.0F;
    constexpr PhantomCore::Size ReplayKnob{14, 14};
    constexpr Color TransportFill = ui_colors::Rgb(0xE6EEF9), FooterFill = ui_colors::Rgb(0xFFFFFF, .7F);
    constexpr Color ArtistText = ui_colors::Rgb(0xFFFFFF, .72F), ModeBadgeFill = ui_colors::Rgb(0xFFFFFF, .12F);
    constexpr Color FieldFill = ui_colors::Rgb(0xFFFFFF, .74F), FieldUnderline = ui_colors::Rgb(0xB5CFF5);
    constexpr Color FieldDisabled = ui_colors::Rgb(0xFFFFFF, .35F);
    constexpr float FormLabelSize = 14;
    // A form switch's track at its row's right end and the caption before it.
    constexpr float FormSwitchWidth = 44, FormSwitchHeight = 24, FormSwitchCaptionSize = 14, SwitchCaptionGap = 12;
    constexpr std::uint16_t FormSwitchCaptionWeight = 600;
    // Compose's tool row and heads (editor_layout gives their places).
    constexpr float ViewTabSize = 13, ViewTabRule = 3, BeatCaptionSize = 12, BeatValueSize = 16, BeatPrefixSize = 13;
    constexpr float SelectionSize = 13;
    constexpr std::uint16_t SelectionWeight = 700;
    constexpr Color ViewTabOff = ui_colors::Faded(theme::Caption, .45F);
    constexpr float ToggleTextSize = 12, HeadCaptionSize = 12, HeadValueSize = 13;
    constexpr float LaneCaptionSize = 14, LaneSpacingCaptionSize = 12, LaneStepSize = 14;
    constexpr float LaneCountSize = 16, PanelCaptionSize = 12;
    constexpr Color SyncopationColor = ui_colors::Rgb(0xA640E6), HighlightColor = ui_colors::Rgb(0xF29A1E);
    constexpr Color ZoneOff = ui_colors::Rgb(0x0F2A47, .16F);
    constexpr std::uint16_t ViewTabWeight = 800, BeatCaptionWeight = 700, ComposeNumberWeight = 800, ToggleWeight = 700;
    constexpr std::uint16_t HeadCaptionWeight = 700, PanelCaptionWeight = 600;
    constexpr Color LaneRowHover = ui_colors::Rgb(0xFFFFFF, .1F);
    constexpr Color LaneStepFill = ui_colors::Rgb(0xFFFFFF, .12F), LaneSpacingCaption = ui_colors::Rgb(0xFFFFFF, .62F);
    // A filter row's switch: the track first, its caption after it.
    constexpr float RowSwitchWidth = 40, RowSwitchHeight = 24, RowSwitchCaptionSize = 13;
    constexpr std::uint16_t RowSwitchCaptionWeight = 600;
    // The Audio tab's steps: a light box over a light-blue line, and the captions beside them.
    constexpr Color AudioStepFill = ui_colors::Rgb(0xFFFFFF, .85F), AudioStepLine = ui_colors::Rgb(0x9CCBFA);
    constexpr float AudioStepSize = 15, AudioStepLineHeight = 2, AudioTextSize = 13;
    constexpr std::uint16_t AudioStepWeight = 800, AudioWindowWeight = 800, AudioCaptionWeight = 700;
    constexpr std::uint16_t FormLabelWeight = 700;
    // The saved band over the editor: black, not the navy of the menus, so it reads as a notice (osu!).
    constexpr Color SavedBandFill = ui_colors::Rgb(0x000000, .62F), SavedFileText = ui_colors::Rgb(0xFFFFFF, .8F);
    constexpr float SavedTitleSize = 24, SavedFileSize = 13;
    constexpr std::uint16_t SavedTitleWeight = 800, SavedFileWeight = 600;
    constexpr float TitleSize = 15, NameSize = 14, BadgeTextSize = 12, StatusSize = 13, LengthSize = 13;
    constexpr std::uint16_t TitleWeight = 800, NameWeight = 600, BadgeWeight = 800, StatusWeight = 600, LengthWeight = 700;
    // An alert's plain and irreversible buttons: a 2px underline, light at rest, strong while pointed or held.
    constexpr float DialogUnderline = 2;
    constexpr Color PlainUnderline = ui_colors::Rgb(0xB5CFF5), DangerUnderline = ui_colors::Rgb(0xF1C5CF);

    [[nodiscard]] StateColors States(const Color normal, const Color hovered, const Color pressed, const Color disabled)
    {
        StateColors colors = StateColors::Solid(normal);
        colors.hovered = hovered;
        colors.pressed = pressed;
        colors.disabled = disabled;
        return colors;
    }

    // Every panel button but the primary keeps the small rounded box it has always had.
    constexpr float ButtonCorner = 2;

    [[nodiscard]] ButtonStyle MakeButton(const UiFonts &fonts, const StateColors &frame, const Color text)
    {
        ButtonStyle style;
        style.frame = {frame, {}, ButtonCorner};
        style.text = Text(fonts, ButtonTextSize, ButtonWeight, text);
        style.disabledText = DisabledCaption;
        return style;
    }

    [[nodiscard]] ButtonStyle MakePrimary(const UiFonts &fonts)
    {
        ButtonStyle style = MakeButton(fonts, States(theme::Brand, PrimaryHover, theme::BrandDeep, theme::Caption),
                                       ui_colors::White);
        // Square until the skin gives it its slanted shape.
        style.frame.cornerRadius = 0;
        return style;
    }

    [[nodiscard]] ButtonStyle MakeGhost(const UiFonts &fonts)
    {
        ButtonStyle style = MakeButton(fonts, States(ClearFill, GhostHover, GhostPressed, ClearFill), theme::BrandText);
        style.padding = GhostPadding;
        style.iconTint = theme::BrandText;
        style.alignment = TextAlignment::Leading;
        return style;
    }

    [[nodiscard]] SwitchStyle MakeSwitch()
    {
        SwitchStyle style;
        style.on = theme::Brand;
        style.off = SwitchOff;
        style.knob = ui_colors::White;
        style.disabledKnob = DimKnob;
        return style;
    }

    [[nodiscard]] TabStyle MakeTabs(const UiFonts &fonts, const float size)
    {
        TabStyle style;
        style.text = Text(fonts, size, TabWeight, theme::Caption);
        style.chosenText = theme::BrandText;
        style.disabledText = DisabledCaption;
        style.underline = theme::Brand;
        return style;
    }

    [[nodiscard]] TooltipStyle MakeTooltip(const UiFonts &fonts)
    {
        TooltipStyle style;
        style.plate = theme::BrandDeep;
        style.label = Text(fonts, style.regular.textSize, HintWeight, ui_colors::White);
        style.note = Text(fonts, style.regular.textSize, HintNoteWeight, HintNote);
        const auto face = fonts.Number(KeyWeight, true);
        style.key = {{face.font, {}}, KeySize, face.weight, ui_colors::White};
        style.keyFill = KeyFill;
        style.keyLine = KeyLine;
        style.join = Text(fonts, JoinSize, JoinWeight, JoinColour);
        // Colour bands (the JudgeLevel windows): dark numbers on the grade colours; a dark grade gives white itself.
        const auto band = fonts.Number(BandWeight, false);
        style.band = {{band.font, {}}, BandSize, band.weight, theme::Ink};
        return style;
    }

    [[nodiscard]] PopupMenuStyle MakeContextMenu(const UiTheme::ScrollbarLook &scrollbar)
    {
        PopupMenuStyle style;
        style.width = MenuWidth;
        PopupListStyle &list = style.list;
        list.rowHeight = MenuRow;
        list.padding = MenuPadding;
        list.textLeft = MenuTextInset;
        list.textRight = MenuTextInset;
        list.panel = theme::BrandDeep;
        list.cornerRadius = MenuCorner;
        list.edgeThickness = 0;
        list.item = {{TextFont{TextFontSource::System, std::wstring(MenuFaceName)}, {}}, MenuTextSize, MenuWeight,
                     ui_colors::White};
        list.chosenItem = list.item;
        list.empty = list.item;
        list.detail = list.item;
        list.detail.color = MenuDetail;
        list.disabledItem = MenuDisabled;
        list.activeFill = theme::Brand;
        list.activeBar = theme::Brand;
        list.rule = MenuRule;
        list.ruleGap = MenuRuleGap;
        list.scrollbar = scrollbar.style;
        list.scrollbarThickness = scrollbar.thickness;
        return style;
    }

    [[nodiscard]] SwitchStyle MakeRowSwitch(const UiFonts &fonts)
    {
        SwitchStyle style = MakeSwitch();
        style.trackSize = {RowSwitchWidth, RowSwitchHeight};
        style.caption = Text(fonts, RowSwitchCaptionSize, RowSwitchCaptionWeight, theme::Ink);
        style.captionAfterTrack = true;
        style.captionGap = SwitchCaptionGap;
        style.disabledCaption = theme::Ink;
        return style;
    }

    // The small round switch of the transport and the Inspector, its caption before it.
    [[nodiscard]] SwitchStyle MakeSmallSwitch(const UiFonts &fonts)
    {
        SwitchStyle style = MakeSwitch();
        style.off = SmallSwitchOff;
        style.trackSize = {SmallSwitchWidth, SmallSwitchHeight};
        style.knobSize = SmallSwitchKnob;
        style.inset = SmallSwitchInset;
        style.cornerRadius = SmallSwitchHeight * .5F;
        style.caption = Text(fonts, SmallSwitchCaption, FormSwitchCaptionWeight, theme::Ink);
        style.captionGap = SmallSwitchGap;
        return style;
    }

    [[nodiscard]] UiTheme::ComposeLooks MakeComposeLooks(const UiFonts &fonts)
    {
        UiTheme::ComposeLooks looks;
        const auto numberText = [&fonts](const float size, const Color colour) -> ControlTextStyle {
            const auto face = fonts.Number(ComposeNumberWeight, false);
            return {{face.font, {}}, size, face.weight, colour};
        };
        looks.beatCaption = Text(fonts, BeatCaptionSize, BeatCaptionWeight, theme::InkSoft);
        looks.beatValue = numberText(BeatValueSize, theme::Brand);
        looks.beatPrefix = numberText(BeatPrefixSize, theme::Caption);
        const auto slanted = fonts.Number(SelectionWeight, true);
        looks.selection = {{slanted.font, {}}, SelectionSize, slanted.weight, theme::Ink};
        looks.toggle =
            MakeButton(fonts, States(ui_colors::White, PressedFill, GhostPressed, ui_colors::White), theme::BrandText);
        looks.toggle.frame.cornerRadius = 0;
        looks.toggle.text = Text(fonts, ToggleTextSize, ToggleWeight, theme::BrandText);
        looks.toggle.padding = 0;
        looks.toggleOn = looks.toggle;
        // Off (Apply with nothing to apply), the whole button shows at 40%: a pale brand plate whose white caption
        // still reads. White over the plate is what the button at 40% over the panel comes to.
        constexpr float OffOpacity = .4F;
        looks.toggleOn.frame.states =
            States(theme::Brand, PrimaryHover, theme::BrandDeep, ui_colors::Faded(theme::Brand, OffOpacity));
        looks.toggleOn.text.color = ui_colors::White;
        looks.toggleOn.disabledText = ui_colors::White;

        looks.headRow = MakeButton(fonts, States(ClearFill, GhostHover, GhostPressed, ClearFill), theme::Ink);
        looks.headRow.frame.cornerRadius = 0;
        looks.headRowChosen = looks.headRow;
        looks.headRowChosen.frame.states = StateColors::Solid(ui_colors::White);
        looks.headCaption = Text(fonts, HeadCaptionSize, HeadCaptionWeight, theme::Ink);
        looks.headValue = numberText(HeadValueSize, theme::Brand);
        looks.rulerPosition = numberText(HeadValueSize, theme::Brand);
        looks.headMark = theme::Sun;
        looks.headRule = theme::Rule;

        looks.laneRow = looks.headRow;
        looks.laneRow.frame.states = States(ClearFill, LaneRowHover, LaneStepFill, ClearFill);
        looks.laneCaption = Text(fonts, LaneCaptionSize, HeadCaptionWeight, ui_colors::White);
        looks.laneStep = MakeButton(fonts, States(LaneStepFill, LaneSpacingCaption, LaneRowHover, LaneStepFill),
                                    ui_colors::White);
        looks.laneStep.frame.cornerRadius = 0;
        looks.laneStep.text = Text(fonts, LaneStepSize, ComposeNumberWeight, ui_colors::White);
        looks.laneStep.padding = 0;
        looks.laneValue = numberText(LaneCountSize, theme::Sun);
        looks.laneSpacingCaption = Text(fonts, LaneSpacingCaptionSize, HeadCaptionWeight, LaneSpacingCaption);
        looks.laneSpacing = numberText(LaneStepSize, ui_colors::White);
        looks.zoneColors = {SyncopationColor, HighlightColor, theme::Brand};
        looks.zoneOff = ZoneOff;
        looks.bundleOff = ui_colors::Rgb(0x7C8DA6, .2F);
        looks.bundleTarget = ui_colors::Faded(theme::Sun, .14F);
        looks.headGrip = ui_colors::Rgb(0x7C8DA6);
        looks.headGhost = ui_colors::Faded(ui_colors::White, .8F);
        looks.headGhostEdge = theme::Brand;
        looks.headMoved = ui_colors::Faded(ui_colors::White, .7F);
        looks.splitGrip = ui_colors::Rgb(0x8FA6C8);
        looks.splitRing = ui_colors::Faded(ui_colors::White, .6F);

        looks.panelCaption = Text(fonts, PanelCaptionSize, PanelCaptionWeight, theme::Caption);
        TabStyle &segments = looks.segments;
        segments.text = looks.toggle.text;
        segments.chosenText = ui_colors::White;
        segments.background = looks.toggle.frame.states;
        segments.chosenBackground = looks.toggleOn.frame.states;
        segments.border = theme::RuleStrong;
        segments.borderThickness = 1;
        segments.underline = ClearFill;
        looks.panelSwitch = MakeSmallSwitch(fonts);
        looks.remove = looks.toggle;
        looks.remove.text.color = theme::Danger;
        looks.excludeOn = looks.toggleOn;
        looks.excludeOn.frame.states = StateColors::Solid(SyncopationColor);
        looks.kinds = {theme::Brand,
                       ui_colors::Rgb(0x3F6FA8),
                       ui_colors::Rgb(0xB7790B),
                       theme::Brand,
                       ui_colors::Rgb(0xB7790B),
                       ui_colors::Rgb(0xE0353F),
                       ui_colors::Rgb(0x2380DA),
                       {ui_colors::Rgb(0x2A93E8), ui_colors::Rgb(0xE39A1E), ui_colors::Rgb(0x7C8DA6)},
                       {ui_colors::Rgb(0x14A39A), ui_colors::Rgb(0xE0603A), ui_colors::Rgb(0x7A5AE0)}};
        return looks;
    }

    [[nodiscard]] UiTheme::TransportLooks MakeTransportLooks(const UiFonts &fonts)
    {
        UiTheme::TransportLooks looks;
        looks.fill = TransportFill;
        looks.views.text = Text(fonts, ViewTabSize, ViewTabWeight, theme::Caption);
        looks.views.chosenText = theme::BrandText;
        looks.views.disabledText = ViewTabOff;
        looks.views.underline = theme::Brand;
        looks.views.underlineThickness = ViewTabRule;

        looks.play = MakeGhost(fonts);
        looks.play.iconTint = theme::InkSoft;
        looks.play.iconSize = TransportIconSize;
        looks.play.padding = TransportPadding;
        looks.play.alignment = TextAlignment::Center;
        looks.pause = looks.firstNote = looks.lastNote = looks.play;
        looks.metronome = MakeSmallSwitch(fonts);

        looks.rateStep = MakeButton(fonts, States(ui_colors::White, PressedFill, GhostPressed, ui_colors::White), theme::Brand);
        looks.rateStep.frame.cornerRadius = 0;
        looks.rateStep.text = Text(fonts, RateStepSize, RateWeight, theme::Brand);
        looks.rateStep.padding = 0;
        looks.rate = looks.rateStep;
        const auto number = fonts.Number(RateWeight, false);
        looks.rate.text = {{number.font, {}}, RateValueSize, number.weight, theme::Ink};
        looks.changedRate = looks.rate;
        looks.changedRate.text.color = theme::Brand;
        looks.changedRate.underline = ControlFill::Solid(theme::Sun);
        looks.changedRate.underlineHeight = RateLine;

        looks.timeline.rail = ControlFill::Solid(TimelineRail);
        looks.timeline.railHeight = TimelineRailHeight;
        looks.timeline.fill = ControlFill::Solid(TimelineFill);
        looks.timeline.knob = ControlFill::Solid(ui_colors::White);
        looks.timeline.knobSize = TimelineThumb;

        const auto length = fonts.Number(LengthWeight);
        looks.length = {{length.font, {}}, LengthSize, length.weight, theme::Caption};
        return looks;
    }

    [[nodiscard]] UiTheme::EditorLooks MakeEditorLooks(const UiFonts &fonts)
    {
        UiTheme::EditorLooks looks;
        auto &menuButton = looks.menuButton;
        menuButton = MakeButton(fonts, States(ClearFill, EditorMenuHover, EditorMenuOpen, ClearFill), EditorMenuText);
        menuButton.frame.cornerRadius = 0;
        menuButton.text = Text(fonts, EditorMenuTextSize, EditorMenuButtonWeight, EditorMenuText);
        menuButton.padding = 0;

        looks.menu.width = EditorMenuWidth;
        PopupListStyle &list = looks.menu.list;
        list.rowHeight = EditorMenuRow;
        list.padding = EditorMenuPadding;
        list.textLeft = EditorMenuInset;
        list.textRight = EditorMenuInset;
        list.panel = ui_colors::White;
        list.edge = theme::RuleStrong;
        list.edgeThickness = 1;
        list.item = Text(fonts, EditorMenuTextSize, EditorMenuWeight, theme::Ink);
        list.chosenItem = list.item;
        list.empty = list.item;
        list.activeFill = EditorMenuPointed;
        list.activeBarWidth = 0;
        const auto key = fonts.Number(EditorMenuWeight, true);
        list.detail = {{key.font, {}}, EditorMenuKeySize, key.weight, theme::Caption};
        list.disabledItem = EditorMenuDisabled;

        looks.tabs.text = Text(fonts, EditorTabSize, TabWeight, EditorTabText);
        looks.tabs.chosenText = ui_colors::White;
        looks.tabs.disabledText = EditorTabLocked;
        looks.tabs.underline = theme::Sun;
        looks.tabs.underlineThickness = EditorTabRule;

        looks.back = MakeButton(fonts, States(theme::BrandDeep, BackHover, BackPressed, theme::Caption), ui_colors::White);
        looks.back.frame.cornerRadius = 0;
        looks.back.text = Text(fonts, BackTextSize, BackWeight, ui_colors::White);
        looks.back.alignment = TextAlignment::Leading;
        looks.back.padding = BackPadding;
        looks.back.iconSize = BackIconSize;
        looks.back.iconGap = BackIconGap;
        looks.save = MakePrimary(fonts);
        looks.save.text = Text(fonts, SaveTextSize, SaveWeight, ui_colors::White);
        looks.save.padding = SavePadding;

        looks.division.rail = ControlFill::Solid(TimelineRail);
        looks.division.railHeight = DivisionRailHeight;
        looks.division.fill = ControlFill::Solid(theme::Brand);
        looks.division.knob = ControlFill::Solid(theme::Brand);
        looks.division.knobSize = DivisionThumb;

        looks.menuBar = theme::BrandDeep;
        looks.footer = FooterFill;
        looks.rule = theme::RuleStrong;
        looks.cover = DialogScrim;
        looks.title = Text(fonts, TitleSize, TitleWeight, ui_colors::White);
        looks.artist = Text(fonts, NameSize, NameWeight, ArtistText);
        looks.pattern = Text(fonts, NameSize, TitleWeight, theme::Sun);
        const auto badge = fonts.Number(BadgeWeight);
        looks.mode = {{badge.font, {}}, BadgeTextSize, badge.weight, ui_colors::White};
        looks.newLabel = {{badge.font, {}}, BadgeTextSize, badge.weight, theme::BrandDeep};
        looks.modeBadge = ModeBadgeFill;
        looks.newBadge = theme::Sun;
        looks.unsaved = theme::Sun;
        looks.status = Text(fonts, StatusSize, StatusWeight, theme::Danger);
        looks.savedBand = SavedBandFill;
        looks.savedTitle = Text(fonts, SavedTitleSize, SavedTitleWeight, ui_colors::White);
        looks.savedFile = Text(fonts, SavedFileSize, SavedFileWeight, SavedFileText);
        looks.fieldFill = FieldFill;
        looks.fieldUnderline = FieldUnderline;
        looks.fieldDisabled = FieldDisabled;
        looks.formLabel = Text(fonts, FormLabelSize, FormLabelWeight, theme::Ink);
        looks.formSwitch = MakeSwitch();
        looks.formSwitch.trackSize = {FormSwitchWidth, FormSwitchHeight};
        looks.formSwitch.caption = Text(fonts, FormSwitchCaptionSize, FormSwitchCaptionWeight, theme::Ink);
        looks.formSwitch.captionGap = SwitchCaptionGap;

        looks.audioStep = MakeButton(fonts, States(AudioStepFill, PressedFill, GhostPressed, AudioStepFill), theme::Brand);
        looks.audioStep.frame.cornerRadius = 0;
        looks.audioStep.text = Text(fonts, AudioStepSize, AudioStepWeight, theme::Brand);
        looks.audioStep.padding = 0;
        looks.audioStep.underline = ControlFill::Solid(AudioStepLine);
        looks.audioStep.underlineHeight = AudioStepLineHeight;
        const auto window = fonts.Number(AudioWindowWeight, false);
        looks.audioWindow = {{window.font, {}}, AudioTextSize, window.weight, theme::Ink};
        looks.audioCaption = Text(fonts, AudioTextSize, AudioCaptionWeight, theme::InkSoft);
        return looks;
    }

    [[nodiscard]] ModalStyle MakeDialog()
    {
        ModalStyle style;
        style.scrim = DialogScrim;
        return style;
    }

    [[nodiscard]] ButtonStyle Underlined(ButtonStyle style, const Color rest, const Color strong)
    {
        style.underline = {States(rest, strong, strong, rest), {}, 0};
        style.underlineHeight = DialogUnderline;
        return style;
    }

    [[nodiscard]] SliderStyle MakePercentSlider(const UiFonts &fonts)
    {
        SliderStyle style;
        style.rail = ControlFill::Solid(SliderRail);
        style.fill = ControlFill::Solid(theme::Brand);
        style.knob = ControlFill::Solid(theme::BrandDeep);
        const auto face = fonts.Number(SliderValueWeight, false);
        style.valueText = {{face.font, {}}, SliderValueSize, face.weight, theme::Ink};
        style.valueSuffix = L"%";
        return style;
    }

    // Skin parts. A button shape's slanted ends are 3/8 of its picture's height at any height (the 0.375 slope); a
    // slider bar's ends are half its height (its rounded end); a slider thumb is drawn at half the picture's size.
    constexpr float ButtonEndShare = 3.0F / 8.0F, BarEndShare = 0.5F, ThumbScale = 0.5F;
    // A finished picture (a slider part) is shown as drawn; without its own disabled picture it fades to this.
    constexpr Color AsDrawn = ui_colors::White, FadedAsDrawn{1, 1, 1, .45F};

    // A skin picture in its states (key, and key.Hovered, .Pressed, .Disabled when the skin has them) over colours,
    // and the picture's size; none without the key's own picture.
    struct SkinPicture
    {
        StateColors states;
        Size size;
    };

    // The skin images one Refresh leases, kept by the theme while screens draw its styles.
    using HeldImages = std::vector<ImageLease>;

    // The image of a skin key, leased into held; empty when neither it nor the Default Skin's decodes.
    [[nodiscard]] ImageHandle LeaseInto(HeldImages &held, ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                                        const std::filesystem::path &path)
    {
        ImageLease lease = LeaseSkinImage(visuals, skin, path);
        const ImageHandle image = lease.Get();
        if (lease)
            held.push_back(std::move(lease));
        return image;
    }

    [[nodiscard]] std::optional<SkinPicture> ReadPicture(const SkinSetSelection &skin, ScreenVisual2DManager &visuals,
                                                         HeldImages &held, const std::string_view scene,
                                                         const std::string &key, StateColors colours)
    {
        // A picture that does not decode (a broken file in a user skin) falls back to the Default Skin's picture of
        // the same name, like the other skin images; none when that does not decode either.
        const auto image = [&](const std::string &name)
        { return LeaseInto(held, visuals, skin, skin.Image(scene, name)); };
        const ImageHandle normal = image(key);
        const auto size = normal ? visuals.GetImageSize(normal) : std::nullopt;
        if (!size)
            return std::nullopt;
        colours.normalImage = normal;
        colours.hoveredImage = image(key + ".Hovered");
        colours.pressedImage = image(key + ".Pressed");
        colours.disabledImage = image(key + ".Disabled");
        return SkinPicture{colours, *size};
    }

    // A picture in slices with ends end-share of its height wide.
    [[nodiscard]] ControlFill Sliced(const SkinPicture &picture, const float endShare, const bool left, const bool right)
    {
        const float end = picture.size.height * endShare;
        return {picture.states, {left ? end : 0.0F, right ? end : 0.0F, picture.size}, 0.0F};
    }

    // A finished picture (a slider part) as drawn: faded when disabled unless the skin draws its own disabled picture.
    [[nodiscard]] std::optional<SkinPicture> ReadFinished(const SkinSetSelection &skin, ScreenVisual2DManager &visuals,
                                                          HeldImages &held, const std::string_view scene,
                                                          const std::string &key)
    {
        auto picture = ReadPicture(skin, visuals, held, scene, key, StateColors::Solid(AsDrawn));
        if (picture.has_value() && !picture->states.disabledImage)
            picture->states.disabled = FadedAsDrawn;
        return picture;
    }

    // The replay's looks over the editor's, which already have their skin parts when the skin gives them.
    [[nodiscard]] UiTheme::ReplayLooks MakeReplayLooks(const UiFonts &fonts, const UiTheme::EditorLooks &editor,
                                                       const UiTheme::TransportLooks &transport)
    {
        UiTheme::ReplayLooks looks;
        looks.back = editor.back;
        looks.back.text.size = ReplayBackTextSize;
        looks.back.padding = ReplayBackPadding;
        looks.back.iconSize = ReplayBackIconSize;
        looks.play = transport.play;
        looks.play.iconTint = theme::Brand;
        looks.play.iconSize = ReplayIconSize;
        looks.play.padding = ReplayIconPadding;
        looks.pause = transport.pause;
        looks.pause.iconSize = ReplayIconSize;
        looks.pause.padding = ReplayIconPadding;
        looks.pause.iconTint = theme::Brand;
        const auto number = fonts.Number(RateWeight, true);
        looks.jump = MakeGhost(fonts);
        looks.jump.text = {{number.font, {}}, ReplayTextSize, number.weight, theme::Brand};
        looks.jump.alignment = TextAlignment::Center;
        looks.jump.padding = 0;
        looks.rateStep = transport.rateStep;
        looks.rateStep.text.size = ReplayRateStepSize;
        looks.rate = transport.rate;
        looks.rate.text.size = ReplayRateValueSize;
        looks.changedRate = transport.changedRate;
        looks.changedRate.text.size = ReplayRateValueSize;

        looks.bar.rail = ControlFill::Solid(TimelineRail);
        looks.bar.railHeight = ReplayRailHeight;
        looks.bar.fill = ControlFill::Solid(theme::Brand);
        looks.bar.knob = ControlFill::Solid(ui_colors::White);
        looks.bar.knobSize = ReplayKnob;
        const auto time = fonts.Number(RateWeight, false);
        looks.time = {{time.font, {}}, ReplayTimeSize, time.weight, theme::InkSoft};
        looks.strip = theme::Surface;
        looks.rule = theme::RuleStrong;
        looks.flag = theme::BrandDeep;
        looks.flagBars = ui_colors::White;
        looks.bracket = theme::Brand;
        looks.tag = editor.back.frame;
        looks.tag.states.normal = theme::Brand;
        looks.tagText = {{number.font, {}}, ReplayTextSize, number.weight, ui_colors::White};
        return looks;
    }

    void ApplyPrimary(ButtonStyle &style, const SkinSetSelection &skin, ScreenVisual2DManager &visuals,
                      HeldImages &held)
    {
        // The shape is white: the button's colours tint it in each state.
        if (const auto shape = ReadPicture(skin, visuals, held, "Common", "Buttons.Slant", style.frame.states))
            style.frame = Sliced(*shape, ButtonEndShare, true, true);
    }

    // A shape with one slanted end (Back leans at its right end, Save at its left), tinted by the button's colours.
    void ApplySlant(ButtonStyle &style, const SkinSetSelection &skin, ScreenVisual2DManager &visuals, HeldImages &held,
                    const std::string &key, const bool leftEnd)
    {
        if (const auto shape = ReadPicture(skin, visuals, held, "Common", key, style.frame.states))
            style.frame = Sliced(*shape, ButtonEndShare, leftEnd, !leftEnd);
    }

    // An icon the skin cannot give leaves an empty handle: the button then shows no icon.
    [[nodiscard]] ImageHandle ReadIcon(const SkinSetSelection &skin, ScreenVisual2DManager &visuals, HeldImages &held,
                                       const std::string &name)
    {
        return LeaseInto(held, visuals, skin, skin.Image("Common", "Icons." + name));
    }

    // A slider's knob picture: its key after the slider's, and its logical size over its pixels.
    struct SliderKnobPicture
    {
        std::string_view suffix{".Thumb"};
        float scale{ThumbScale};
    };

    void ApplySlider(SliderStyle &style, const SkinSetSelection &skin, ScreenVisual2DManager &visuals, HeldImages &held,
                     const std::string_view scene, const std::string &prefix, const SliderKnobPicture &knob = {})
    {
        if (const auto track = ReadFinished(skin, visuals, held, scene, prefix + ".Track"))
            style.rail = Sliced(*track, BarEndShare, true, true);
        if (const auto fill = ReadFinished(skin, visuals, held, scene, prefix + ".Fill"))
            style.fill = Sliced(*fill, BarEndShare, true, true);
        if (const auto thumb = ReadFinished(skin, visuals, held, scene, prefix + std::string(knob.suffix)))
        {
            style.knob = {thumb->states, {0.0F, 0.0F, thumb->size}, 0.0F};
            style.knobSize = {thumb->size.width * knob.scale, thumb->size.height * knob.scale};
        }
    }
} // namespace

UiTheme::UiTheme(const UiFonts &fonts)
    : fonts_(fonts), searchField_(MakeTextField(fonts, SearchText)),
      formField_{MakeTextField(fonts, FormText), MakeNumberField(fonts, FormNumber)},
      editorField_{MakeTextField(fonts, EditorText), MakeNumberField(fonts, EditorText)}, numberRules_(MakeNumberRules()),
      verticalScrollbar_(MakeScrollbar(VerticalGrab)), horizontalScrollbar_(MakeScrollbar(HorizontalGrab)),
      formDropdown_(MakeDropdown(fonts, FormValue, verticalScrollbar_)),
      compactDropdown_(MakeDropdown(fonts, CompactValue, verticalScrollbar_)),
      modeDropdown_(MakeDropdown(fonts, ModeValue, verticalScrollbar_)), primaryButton_(MakePrimary(fonts)),
      secondaryButton_(MakeButton(fonts, States(SecondaryFill, ui_colors::White, PressedFill, SecondaryFill),
                                  theme::BrandText)),
      ghostButton_(MakeGhost(fonts)), switch_(MakeSwitch()), rowSwitch_(MakeRowSwitch(fonts)), formTabs_(MakeTabs(fonts, FormTabSize)),
      compactTabs_(MakeTabs(fonts, CompactTabSize)), percentSlider_(MakePercentSlider(fonts)),
      tooltip_(MakeTooltip(fonts)), contextMenu_(MakeContextMenu(verticalScrollbar_)), dialog_(MakeDialog()),
      alertButton_(Underlined(secondaryButton_, PlainUnderline, theme::Brand)),
      dangerButton_(Underlined(MakeButton(fonts, States(SecondaryFill, theme::DangerSurface, PressedFill, SecondaryFill),
                                          theme::Danger),
                               DangerUnderline, theme::Danger)),
      editor_(MakeEditorLooks(fonts)), compose_(MakeComposeLooks(fonts)), transport_(MakeTransportLooks(fonts)),
      replay_(MakeReplayLooks(fonts, editor_, transport_))
{
}

void UiTheme::Refresh(const SkinSetSelection &skin, ScreenVisual2DManager &visuals)
{
    // The screens see the new styles from the next frame: until the next Refresh the previous skin's images stay
    // leased, so a screen that still draws the old styles this frame keeps its pictures.
    std::vector<ImageLease> held;
    primaryButton_ = MakePrimary(*fonts_);
    ApplyPrimary(primaryButton_, skin, visuals, held);
    percentSlider_ = MakePercentSlider(*fonts_);
    ApplySlider(percentSlider_, skin, visuals, held, "Options", "Slider");
    editor_ = MakeEditorLooks(*fonts_);
    compose_ = MakeComposeLooks(*fonts_);
    transport_ = MakeTransportLooks(*fonts_);
    ApplySlant(editor_.back, skin, visuals, held, "Buttons.SlantRight", false);
    ApplySlant(editor_.save, skin, visuals, held, "Buttons.SlantLeft", true);
    editor_.back.icon = ReadIcon(skin, visuals, held, "arrow-left");
    transport_.play.icon = ReadIcon(skin, visuals, held, "play");
    transport_.pause.icon = ReadIcon(skin, visuals, held, "pause");
    transport_.firstNote.icon = ReadIcon(skin, visuals, held, "prev");
    transport_.lastNote.icon = ReadIcon(skin, visuals, held, "next");
    ApplySlider(transport_.timeline, skin, visuals, held, "Editor", "Timeline");
    ApplySlider(editor_.division, skin, visuals, held, "Editor", "Division");
    replay_ = MakeReplayLooks(*fonts_, editor_, transport_);
    ApplySlider(replay_.bar, skin, visuals, held, "InGame", "Progress", {".Marker", ProgressMarkerScale});
    previousImages_ = std::exchange(images_, std::move(held));
    ++revision_;
}

void UiTheme::ReleaseImages() noexcept
{
    images_.clear();
    previousImages_.clear();
}

const TextFieldStyle &UiTheme::FormField(const bool number) const noexcept
{
    return number ? formField_.number : formField_.text;
}

const TextFieldStyle &UiTheme::EditorField(const bool number) const noexcept
{
    return number ? editorField_.number : editorField_.text;
}

const UiTheme::ScrollbarLook &UiTheme::Scrollbar(const ScrollAxis axis) const noexcept
{
    return axis == ScrollAxis::Horizontal ? horizontalScrollbar_ : verticalScrollbar_;
}

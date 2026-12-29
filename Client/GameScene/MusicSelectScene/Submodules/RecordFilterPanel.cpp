#include "RecordFilterPanel.h"
#include "Texts/PlayOptionMarks.h"
#include "Presentation/DisplayText.h"
#include "SongSelectionText.h"
#include "Presentation/NodeParts.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiKit.h"
#include <algorithm>
#include <utility>

using namespace PhantomCore;
using namespace ui_modal;

namespace
{
    // Body geometry (popups.css Record filters): the Current options switch, then options on the left, ranges, seed and
    // results on the right.
    constexpr float Width = 760, ColumnWidth = 344, RightLeft = 368, HeadingHeight = 20;
    constexpr float CurrentHeight = 28, HeadingTop = CurrentHeight + 8, HeadingPitch = 30;
    constexpr float ChoiceTop = HeadingTop + HeadingPitch, ChoicePitch = 42, ChoiceHeight = 36, TabHeight = 34, TabGap = 10;
    // A tab is its 12px text and 4 more; a mode option tab is at least this wide.
    constexpr float CompactTabText = 12, TabRoom = 4, ModeTabMinimum = 18;

    // The tabs side by side with their gaps.
    [[nodiscard]] float TabsWidth(Visual2DNode &group)
    {
        float width = 0;
        for (const auto &tab : ui_kit::TabsOf(group).Tabs())
            width += tab.width + TabGap;
        return std::max(width - TabGap, 0.0F);
    }
    constexpr float RangeHeadTop = HeadingTop + HeadingPitch, RangeTop = RangeHeadTop + 24, RangePitch = 48, RowHeight = 40;
    constexpr float MinimumLeft = RightLeft + 160, FieldWidth = 88, RowGap = 4;
    constexpr float MaximumLeft = MinimumLeft + FieldWidth + 8;
    constexpr float ResultsTop = RangeTop + RangePitch * static_cast<float>(RecordFilterValueRowCount) + 12;
    constexpr std::size_t ResultFlagBegin = 7; // Completed, Cleared, PauseMenuUsed sit under the ranges.
    // The body's height with the results' last row; more mode option rows than fit beside it make it taller.
    constexpr float FixedBodyHeight =
        ResultsTop + HeadingPitch + ChoicePitch * static_cast<float>(RecordFilterFlagCount - ResultFlagBegin - 1) + ChoiceHeight;
    constexpr std::array ChoiceKeys{"PlayOptions.mirror", "PlayOptions.random", "PlayOptions.metronome",
                                    "PlayOptions.ignoreScroll", "PlayOptions.musicPitch", "PlayOptions.hitPitch",
                                    "RecordFilter.judgeOverride", "RecordFilter.completed", "RecordFilter.cleared",
                                    "RecordFilter.pauseMenuUsed", "RecordFilter.scrollUnit"};
    static_assert(ChoiceKeys.size() == RecordFilterFlagCount + 1);
    constexpr std::array RowKeys{"RecordFilter.judgeLevel", "RecordFilter.accelerate", "RecordFilter.scrollSpeed",
                                 "RecordFilter.probability", "RecordFilter.seed"};
    static_assert(RowKeys.size() == RecordFilterValueRowCount);
    constexpr std::array<std::wstring_view, 9> Placeholders{L"1.00", L"100.00", L"0.5", L"2.0", L"", L"", L"0", L"100",
                                                            L"uint64"};

    // Choice rows: options from the top of the left column, then the scroll unit and the mode options; results
    // under the ranges.
    struct ChoicePlace
    {
        float left, top;
    };
    [[nodiscard]] ChoicePlace ChoiceAt(const std::size_t index) noexcept
    {
        if (index >= ResultFlagBegin && index < RecordFilterFlagCount)
            return {RightLeft, ResultsTop + HeadingPitch + ChoicePitch * static_cast<float>(index - ResultFlagBegin)};
        const std::size_t slot = index == RecordFilterFlagCount ? ResultFlagBegin : index;
        return {0, ChoiceTop + ChoicePitch * static_cast<float>(slot)};
    }
    // The first mode option row, under the scroll unit; the next ones follow ChoicePitch apart.
    constexpr float ModeOptionTop = ChoiceTop + ChoicePitch * static_cast<float>(ResultFlagBegin + 1);
    static_assert(ModeOptionTop + ChoiceHeight <= FixedBodyHeight, "One mode option row fits in the left column.");
    [[nodiscard]] float ModeOptionY(const std::size_t row) noexcept
    {
        return ModeOptionTop + ChoicePitch * static_cast<float>(row);
    }
    [[nodiscard]] float RangeY(const std::size_t row) noexcept
    {
        return RangeTop + RangePitch * static_cast<float>(row);
    }
} // namespace

void RecordFilterPanel::Initialize(Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                                   ScreenVisual2DManager *visuals)
{
    canvas_ = canvas;
    texts_ = texts;
    modal_.emplace(canvas, skin, *theme_,
                   UiModal::Setup{"RecordFilter", Width, true, true, Borrowed<ScreenVisual2DManager>(visuals)});
    auto &body = modal_->Body();
    currentOptions_ = ui_kit::Switch(theme_->RowSwitch(), body, {}, "RecordFilter.CurrentOptions");
    optionsHeading_ = CreateText(theme_->Fonts(), body, "RecordFilter.Options", 14, 900, Ink);
    rangesHeading_ = CreateText(theme_->Fonts(), body, "RecordFilter.Ranges", 14, 900, Ink);
    resultsHeading_ = CreateText(theme_->Fonts(), body, "RecordFilter.Results", 14, 900, Ink);
    minimum_ = CreateText(theme_->Fonts(), body, "RecordFilter.Minimum", 13, 700, Caption);
    maximum_ = CreateText(theme_->Fonts(), body, "RecordFilter.Maximum", 13, 700, Caption);
    for (std::size_t i = 0; i < ChoiceCount; ++i)
    {
        const auto name = "RecordFilter.Choice." + std::to_string(i);
        choiceLabels_[i] = CreateText(theme_->Fonts(), body, name + ".Label", 13, 600, Ink);
        choiceRules_[i] = CreateRule(body, name + ".Rule");
        choices_[i] = ui_kit::Tabs(theme_->CompactTabs(), body, TabGap, name + ".Tabs");
    }
    // The mode option rows are made by Open for the records' mode (ShowModeOptions).
    modeOptions_.clear();
    modeOptionRows_.clear();
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
    {
        // The switch is its whole row up to the fields: a press on the row's name turns it too.
        switches_[row] = ui_kit::Switch(theme_->RowSwitch(), body, {}, "RecordFilter.Switch." + std::to_string(row));
    }
    for (std::size_t i = 0; i < fields_.size(); ++i)
    {
        fields_[i] = CreateField(*theme_, body, "RecordFilter.Field." + std::to_string(i), true);
        FieldInput(*fields_[i]).SetPlaceholder(std::wstring(Placeholders[i]));
    }
    RefreshTexts();
    Layout();
}

void RecordFilterPanel::ShowModeOptions(std::vector<ModeOptionDefinition> modeOptions)
{
    if (modeOptions == modeOptions_ || !canvas_)
        return;
    RemoveModeOptionRows();
    modeOptions_ = std::move(modeOptions);
    auto &body = modal_->Body();
    for (const auto &definition : modeOptions_)
    {
        const auto name = "RecordFilter." + ModeOptionNodeName(definition.key); // RecordFilter.MaxStrokes
        ModeOptionRow row;
        row.label = Borrowed<Visual2DNode>(CreateText(theme_->Fonts(), body, name + ".Label", 13, 600, Ink));
        row.rule = Borrowed<Visual2DNode>(CreateRule(body, name + ".Rule"));
        // Tab 0 is Any, tab i the value minimum + i - 1 (RecordFilterDraft::modeOptions); RefreshTexts names them.
        row.tabs = Borrowed<Visual2DNode>(ui_kit::Tabs(theme_->CompactTabs(), body, TabGap, name + ".Tabs"));
        modeOptionRows_.push_back(std::move(row));
    }
}

void RecordFilterPanel::RemoveModeOptionRows() noexcept
{
    // The rows end their borrows before their nodes go.
    std::vector<NodeId> ids;
    for (const auto &row : modeOptionRows_)
        ids.insert(ids.end(), {row.label->Id(), row.rule->Id(), row.tabs->Id()});
    modeOptionRows_.clear();
    if (canvas_.Get())
    {
        auto &body = modal_->Body();
        for (const NodeId id : ids)
            static_cast<void>(body.RemoveChild(id));
    }
    modeOptions_.clear();
}

float RecordFilterPanel::BodyHeight() const noexcept
{
    if (modeOptionRows_.empty())
        return FixedBodyHeight;
    return std::max(FixedBodyHeight, ModeOptionY(modeOptionRows_.size() - 1) + ChoiceHeight);
}

std::size_t RecordFilterPanel::ModeOptionTab(const ModeOptionDefinition &definition) const
{
    const auto found = draft_.modeOptions.find(definition.key);
    return found == draft_.modeOptions.end() ? 0 : found->second;
}

void RecordFilterPanel::Open(const RecordFilter &filter, std::vector<ModeOptionDefinition> modeOptions)
{
    ShowModeOptions(std::move(modeOptions));
    draft_ = FormatRecordFilter(filter, modeOptions_);
    error_.reset();
    applied_.reset();
    modal_->SetVisible(true);
    RefreshTexts();
    RefreshValues();
    Layout();
}

// Hiding the modal hides its fields; the Scene's keyboard router then drops a field's focus.
void RecordFilterPanel::Close() noexcept
{
    if (modal_)
        modal_->SetVisible(false);
    ++revision_;
}

void RecordFilterPanel::Shutdown() noexcept
{
    Close();
    // The Canvas that owns the mode option nodes is going away with the others; only the pointers are dropped.
    modeOptionRows_.clear();
    modeOptions_.clear();
    // The node borrows end before the dialog destroys the nodes.
    currentOptions_.Reset();
    optionsHeading_.Reset();
    rangesHeading_.Reset();
    resultsHeading_.Reset();
    minimum_.Reset();
    maximum_.Reset();
    for (auto &node : choiceLabels_)
        node.Reset();
    for (auto &node : choices_)
        node.Reset();
    for (auto &node : choiceRules_)
        node.Reset();
    for (auto &node : switches_)
        node.Reset();
    for (auto &node : fields_)
        node.Reset();
    modal_.reset();
    canvas_.Reset();
    texts_.Reset();
}

void RecordFilterPanel::SetViewport(const std::uint32_t height)
{
    height_ = height;
    if (canvas_.Get())
        Layout();
}

void RecordFilterPanel::Layout()
{
    if (!canvas_ || height_ == 0)
        return;
    ++revision_;
    const float h = BodyHeight();
    modal_->Layout(h);
    Place(*currentOptions_, {0, 0, ColumnWidth, CurrentHeight}, h);
    Place(*optionsHeading_, {0, HeadingTop, ColumnWidth, HeadingHeight}, h);
    Place(*rangesHeading_, {RightLeft, HeadingTop, ColumnWidth, HeadingHeight}, h);
    Place(*resultsHeading_, {RightLeft, ResultsTop, ColumnWidth, HeadingHeight}, h);
    Place(*minimum_, {MinimumLeft, RangeHeadTop, FieldWidth, 16}, h);
    Place(*maximum_, {MaximumLeft, RangeHeadTop, FieldWidth, 16}, h);
    for (std::size_t i = 0; i < ChoiceCount; ++i)
    {
        const auto place = ChoiceAt(i);
        Place(*choiceLabels_[i], {place.left, place.top, ColumnWidth - 120, ChoiceHeight}, h);
        // Tabs sit at the right end of the column over a 1px rule.
        // The group is exactly as wide as its tabs (computed once), so it never scrolls by a rounding.
        const float tabsWidth = TabsWidth(*choices_[i]);
        const float tabsLeft = place.left + ColumnWidth - tabsWidth;
        Place(*choices_[i], {tabsLeft, place.top, tabsWidth, TabHeight}, h);
        Place(*choiceRules_[i], {tabsLeft, place.top + TabHeight - 1, tabsWidth, 1}, h);
    }
    LayoutModeOptions(h);
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
    {
        const float top = RangeY(row);
        Place(*switches_[row], {RightLeft, top, MinimumLeft - RowGap - RightLeft, RowHeight}, h);
    }
    for (std::size_t i = 0; i + 1 < fields_.size(); ++i)
        PlaceField(*fields_[i], {i % 2 == 0 ? MinimumLeft : MaximumLeft, RangeY(i / 2), FieldWidth, RowHeight}, h);
    PlaceField(*fields_.back(), {MinimumLeft, RangeY(RecordFilterValueRowCount - 1), MaximumLeft + FieldWidth - MinimumLeft,
                                 RowHeight},
               h);
    RefreshRows();
}

void RecordFilterPanel::LayoutModeOptions(const float h)
{
    // Same look as the choice rows: label on the left, tabs at the right end of the column over a rule.
    for (std::size_t index = 0; index < modeOptionRows_.size(); ++index)
    {
        const auto &row = modeOptionRows_[index];
        const float top = ModeOptionY(index);
        Place(*row.label, {0, top, ColumnWidth - 160, ChoiceHeight}, h);
        const float tabsWidth = TabsWidth(*row.tabs);
        const float tabsLeft = ColumnWidth - tabsWidth;
        Place(*row.tabs, {tabsLeft, top, tabsWidth, TabHeight}, h);
        Place(*row.rule, {tabsLeft, top + TabHeight - 1, tabsWidth, 1}, h);
    }
}

void RecordFilterPanel::RefreshTexts()
{
    if (!canvas_ || !optionsHeading_)
        return;
    ++revision_;
    modal_->SetTexts(texts_->Get("RecordFilter.title"), texts_->Get("RecordFilter.reset"),
                    texts_->Get("RecordFilter.cancel"), texts_->Get("RecordFilter.apply"));
    ui_kit::SwitchOf(*currentOptions_).SetCaption(std::wstring(texts_->Get("RecordFilter.currentOptions")));
    SetText(theme_->Fonts(), *optionsHeading_, texts_->Get("RecordFilter.options"));
    SetText(theme_->Fonts(), *rangesHeading_, texts_->Get("RecordFilter.ranges"));
    SetText(theme_->Fonts(), *resultsHeading_, texts_->Get("RecordFilter.results"));
    SetText(theme_->Fonts(), *minimum_, texts_->Get("RecordFilter.minimum"));
    SetText(theme_->Fonts(), *maximum_, texts_->Get("RecordFilter.maximum"));
    const std::array<std::wstring, 3> flagItems{std::wstring{texts_->Get("RecordFilter.any")},
                                                std::wstring{texts_->Get("RecordFilter.on")},
                                                std::wstring{texts_->Get("RecordFilter.off")}};
    const PlayOptionUnits units = PlayOptionUnitsOf(*texts_);
    const std::array<std::wstring, 3> unitItems{flagItems[0], display_text::UnitOf(units.multiplier),
                                                display_text::UnitOf(units.bpm)};
    for (std::size_t i = 0; i < ChoiceCount; ++i)
    {
        SetText(theme_->Fonts(), *choiceLabels_[i], texts_->Get(ChoiceKeys[i]));
        const auto &items = i == RecordFilterFlagCount ? unitItems : flagItems;
        ui_kit::TabsOf(*choices_[i]).SetTabs(RowTabs({items.begin(), items.end()}, 0.0F));
    }
    for (std::size_t index = 0; index < modeOptionRows_.size(); ++index)
    {
        const auto &definition = modeOptions_[index];
        const auto &row = modeOptionRows_[index];
        // The option's name as Play options shows it (ModeOptionDefinition::textKey).
        const auto label = "PlayOptions." + definition.textKey;
        SetText(theme_->Fonts(), *row.label, texts_->Get(label));
        std::vector<std::wstring> labels{flagItems[0]};
        for (int value = definition.minimum; value <= definition.maximum; ++value)
            labels.push_back(std::to_wstring(value));
        ui_kit::TabsOf(*row.tabs).SetTabs(RowTabs(labels, ModeTabMinimum));
    }
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
        ui_kit::SwitchOf(*switches_[row]).SetCaption(std::wstring(texts_->Get(RowKeys[row])));
    modal_->SetStatus(!error_ ? std::wstring{}
                             : std::wstring{texts_->Get("RecordFilter.error")} +
                                   song_select::DecodeDisplayText(*error_));
    ShowRowsUsable();
    if (IsVisible())
        Layout();
}

std::vector<Tab> RecordFilterPanel::RowTabs(const std::vector<std::wstring> &labels, const float minimum) const
{
    std::vector<Tab> tabs;
    for (const auto &label : labels)
        tabs.push_back({.label = label,
                        .width = std::max(EstimateWidth(label, CompactTabText) + TabRoom, minimum),
                        .enabled = !draft_.currentOptions});
    return tabs;
}

void RecordFilterPanel::ShowRowsUsable()
{
    // A switch turned off by the draft keeps its name in ink; here every name fades like the control beside it.
    SwitchStyle look = theme_->RowSwitch();
    const float alpha = draft_.currentOptions ? look.disabledAlpha : 1.0F;
    if (draft_.currentOptions)
        look.disabledCaption.reset();
    for (const auto &row : switches_)
        ui_kit::SwitchOf(*row).SetStyle(look);
    const auto tint = [alpha](Visual2DNode &text, const Color colour)
    { ui_node::Require<TextVisualComponent>(text).SetTextColor(ui_colors::Faded(colour, alpha)); };
    for (const auto *heading : {&optionsHeading_, &rangesHeading_, &resultsHeading_})
        tint(**heading, Ink);
    for (const auto *bound : {&minimum_, &maximum_})
        tint(**bound, Caption);
    for (const auto &label : choiceLabels_)
        tint(*label, Ink);
    for (const auto &row : modeOptionRows_)
        tint(*row.label, Ink);
}

void RecordFilterPanel::RefreshValues()
{
    ++revision_;
    for (std::size_t i = 0; i < fields_.size(); ++i)
        SetFieldText(*fields_[i], draft_.values[i]);
    RefreshRows();
}

void RecordFilterPanel::RefreshRows()
{
    const bool usable = !draft_.currentOptions;
    ui_kit::ShowSwitch(*currentOptions_, draft_.currentOptions, true);
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
        ui_kit::ShowSwitch(*switches_[row], draft_.IsRowOn(row), usable && draft_.HasValue(row));
    for (std::size_t i = 0; i < ChoiceCount; ++i)
        ui_kit::TabsOf(*choices_[i]).SetChosen(draft_.choices[i]);
    for (std::size_t index = 0; index < modeOptionRows_.size(); ++index)
        ui_kit::TabsOf(*modeOptionRows_[index].tabs).SetChosen(ModeOptionTab(modeOptions_[index]));
    paintedFocus_.reset();
    for (std::size_t i = 0; i < fields_.size(); ++i)
    {
        StyleField(*fields_[i], usable);
        if (FieldInput(*fields_[i]).HasKeyboardFocus())
            paintedFocus_ = i;
    }
}

void RecordFilterPanel::FollowFields()
{
    bool changed = false;
    std::optional<std::size_t> focused;
    for (std::size_t i = 0; i < fields_.size(); ++i)
    {
        const TextFieldComponent &input = FieldInput(*fields_[i]);
        if (input.HasKeyboardFocus())
            focused = i;
        const std::wstring_view text = input.Text();
        if (text == draft_.values[i])
            continue;
        draft_.SetValue(i, std::wstring(text));
        changed = true;
    }
    if (changed || focused != paintedFocus_)
        RefreshRows();
}

void RecordFilterPanel::TryApply()
{
    FollowFields();
    auto parsed = ParseRecordFilter(draft_, modeOptions_);
    if (auto *problem = std::get_if<std::string>(&parsed))
    {
        error_ = std::move(*problem);
        RefreshTexts();
        return;
    }
    applied_ = std::move(std::get<RecordFilter>(parsed));
    Close();
}

void RecordFilterPanel::Reset()
{
    draft_ = {};
    error_.reset();
    RefreshValues();
    RefreshTexts();
}

bool RecordFilterPanel::ProcessAction(const Action &action)
{
    if (!IsVisible())
        return false;
    if (const auto request = FieldRequestOf(fields_, action))
    {
        if (*request == FieldRequest::Apply)
            TryApply();
        else if (*request == FieldRequest::Close)
            Close();
        return true;
    }
    if (ProcessChoice(action))
        return true;
    if (action.Type() != ActionType::Clicked)
        return false;
    if (modal_->IsPrimary(action.source))
    {
        TryApply();
        return true;
    }
    if (modal_->IsClose(action.source) || modal_->IsCancel(action.source))
    {
        Close();
        return true;
    }
    if (modal_->IsReset(action.source))
    {
        Reset();
        return true;
    }
    return false;
}

bool RecordFilterPanel::ProcessChoice(const Action &action)
{
    if (action.source == currentOptions_->Id())
    {
        FollowFields();
        draft_.currentOptions = !draft_.currentOptions;
        RefreshRows();
        RefreshTexts();
        return true;
    }
    const std::optional<std::size_t> tab = action.SelectedIndex();
    for (std::size_t i = 0; i < ChoiceCount; ++i)
        if (tab && action.source == choices_[i]->Id())
        {
            draft_.choices[i] = *tab;
            RefreshRows();
            return true;
        }
    for (std::size_t index = 0; index < modeOptionRows_.size(); ++index)
        if (tab && action.source == modeOptionRows_[index].tabs->Id())
        {
            draft_.modeOptions[modeOptions_[index].key] = *tab;
            RefreshRows();
            return true;
        }
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
        if (action.source == switches_[row]->Id())
        {
            FollowFields();
            // The switch turned itself over; the draft decides, and the switch shows the draft again.
            static_cast<void>(draft_.ToggleRow(row));
            RefreshRows();
            return true;
        }
    return false;
}

void RecordFilterPanel::ProcessInput(const InputState &input, const KeyboardResult &keys)
{
    if (!IsVisible())
        return;
    FollowFields();
    // Esc and Enter are the Cancel and Apply buttons' clicks.
    if (const auto click = modal_->KeyClick(input, keys))
        static_cast<void>(ProcessAction(*click));
}

std::optional<RecordFilter> RecordFilterPanel::TakeApplied()
{
    return std::exchange(applied_, std::nullopt);
}

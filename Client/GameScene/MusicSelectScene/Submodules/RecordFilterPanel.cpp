#include "RecordFilterPanel.h"
#include "SongSelectionText.h"
#include <algorithm>
#include <utility>

using namespace PhantomCore;
using namespace ui_modal;

namespace
{
    // Body geometry (popups.css Record filters): options on the left, ranges, seed and results on the right.
    constexpr float Width = 760, ColumnWidth = 344, RightLeft = 368, HeadingHeight = 20;
    constexpr float ChoiceTop = 30, ChoicePitch = 42, ChoiceHeight = 36, TabHeight = 34, TabGap = 10;
    constexpr float RangeHeadTop = 30, RangeTop = 54, RangePitch = 48, RowHeight = 40;
    constexpr float LabelLeft = RightLeft + 52, MinimumLeft = RightLeft + 160, FieldWidth = 88;
    constexpr float MaximumLeft = MinimumLeft + FieldWidth + 8;
    constexpr float ResultsTop = RangeTop + RangePitch * static_cast<float>(RecordFilterValueRowCount) + 12;
    constexpr std::size_t ResultFlagBegin = 7; // Completed, Cleared, PauseMenuUsed sit under the ranges.
    // The body's height with the results' last row; more mode option rows than fit beside it make it taller.
    constexpr float FixedBodyHeight =
        ResultsTop + ChoiceTop + ChoicePitch * static_cast<float>(RecordFilterFlagCount - ResultFlagBegin - 1) + ChoiceHeight;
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
            return {RightLeft, ResultsTop + ChoiceTop + ChoicePitch * static_cast<float>(index - ResultFlagBegin)};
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
                                   IWindowControl *window, ScreenVisual2DManager *visuals)
{
    canvas_ = &canvas;
    texts_ = &texts;
    modal_.emplace(canvas, skin, fonts_, UiModal::Setup{"RecordFilter", Width, true, true, visuals});
    auto &body = modal_->Body();
    optionsHeading_ = &CreateText(fonts_, body, "RecordFilter.Options", 14, 900, Ink);
    rangesHeading_ = &CreateText(fonts_, body, "RecordFilter.Ranges", 14, 900, Ink);
    resultsHeading_ = &CreateText(fonts_, body, "RecordFilter.Results", 14, 900, Ink);
    minimum_ = &CreateText(fonts_, body, "RecordFilter.Minimum", 13, 700, Caption);
    maximum_ = &CreateText(fonts_, body, "RecordFilter.Maximum", 13, 700, Caption);
    for (std::size_t i = 0; i < ChoiceCount; ++i)
    {
        const auto name = "RecordFilter.Choice." + std::to_string(i);
        choiceLabels_[i] = &CreateText(fonts_, body, name + ".Label", 13, 600, Ink);
        choiceRules_[i] = &CreateRule(body, name + ".Rule");
        for (std::size_t item = 0; item < 3; ++item)
            choices_[i][item] = &CreateTab(fonts_, body, name + "." + std::to_string(item), {}, 12);
    }
    // The mode option rows are made by Open for the records' mode (ShowModeOptions).
    modeOptions_.clear();
    modeOptionRows_.clear();
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
    {
        switches_[row] = &CreateSwitch(body, "RecordFilter.Switch." + std::to_string(row));
        rowLabels_[row] = &CreateText(fonts_, body, "RecordFilter.RangeLabel." + std::to_string(row), 13, 600, Ink);
    }
    for (std::size_t i = 0; i < fields_.size(); ++i)
    {
        fields_[i] = &CreateField(fonts_, body, "RecordFilter.Field." + std::to_string(i), true);
        if (!window)
            continue;
        inputs_[i] = window->CreateTextInput();
        if (!inputs_[i])
            throw std::runtime_error("Cannot create record filter input.");
        inputs_[i]->SetColors(0x16294A, 0xFFFFFF);
        inputs_[i]->SetPlaceholder(Placeholders[i]);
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
        row.label = &CreateText(fonts_, body, name + ".Label", 13, 600, Ink);
        row.rule = &CreateRule(body, name + ".Rule");
        // Tab 0 is Any, tab i the value minimum + i - 1 (RecordFilterDraft::modeOptions).
        const auto tabs = static_cast<std::size_t>(definition.maximum - definition.minimum) + 2;
        for (std::size_t item = 0; item < tabs; ++item)
            row.tabs.push_back(&CreateTab(fonts_, body, name + "." + std::to_string(item), {}, 12));
        modeOptionRows_.push_back(std::move(row));
    }
}

void RecordFilterPanel::RemoveModeOptionRows() noexcept
{
    if (canvas_)
    {
        auto &body = modal_->Body();
        for (const auto &row : modeOptionRows_)
        {
            static_cast<void>(body.RemoveChild(row.label->Id()));
            static_cast<void>(body.RemoveChild(row.rule->Id()));
            for (const auto *tab : row.tabs)
                static_cast<void>(body.RemoveChild(tab->Id()));
        }
    }
    modeOptionRows_.clear();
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

void RecordFilterPanel::Close() noexcept
{
    for (auto &input : inputs_)
        if (input)
        {
            input->Blur();
            input->SetVisible(false);
        }
    if (modal_)
        modal_->SetVisible(false);
}

void RecordFilterPanel::Shutdown() noexcept
{
    Close();
    for (auto &input : inputs_)
        input.reset();
    // The Canvas that owns the mode option nodes is going away with the others; only the pointers are dropped.
    modeOptionRows_.clear();
    modeOptions_.clear();
    modal_.reset();
    canvas_ = nullptr;
    texts_ = nullptr;
}

void RecordFilterPanel::SetViewport(const std::uint32_t height)
{
    height_ = height;
    if (canvas_)
        Layout();
}

void RecordFilterPanel::Layout()
{
    if (!canvas_ || height_ == 0)
        return;
    const float h = BodyHeight();
    modal_->Layout(h);
    Place(*optionsHeading_, {0, 0, ColumnWidth, HeadingHeight}, h);
    Place(*rangesHeading_, {RightLeft, 0, ColumnWidth, HeadingHeight}, h);
    Place(*resultsHeading_, {RightLeft, ResultsTop, ColumnWidth, HeadingHeight}, h);
    Place(*minimum_, {MinimumLeft, RangeHeadTop, FieldWidth, 16}, h);
    Place(*maximum_, {MaximumLeft, RangeHeadTop, FieldWidth, 16}, h);
    for (std::size_t i = 0; i < ChoiceCount; ++i)
    {
        const auto place = ChoiceAt(i);
        Place(*choiceLabels_[i], {place.left, place.top, ColumnWidth - 120, ChoiceHeight}, h);
        // Tabs sit at the right end of the column over a 1px rule.
        float right = place.left + ColumnWidth;
        float tabsLeft = right;
        for (std::size_t item = 3; item-- > 0;)
        {
            auto &tab = *choices_[i][item];
            const float width = EstimateWidth(tab.GetComponent<TextVisualComponent>()->Text(), 12) + 4;
            Place(tab, {right - width, place.top, width, TabHeight}, h);
            SetTabSelected(tab, draft_.choices[i] == item);
            tabsLeft = right - width;
            right -= width + TabGap;
        }
        Place(*choiceRules_[i], {tabsLeft, place.top + TabHeight - 1, place.left + ColumnWidth - tabsLeft, 1}, h);
    }
    LayoutModeOptions(h);
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
    {
        const float top = RangeY(row);
        Place(*switches_[row], {RightLeft, top + 8, 40, 24}, h);
        Place(*rowLabels_[row], {LabelLeft, top, MinimumLeft - LabelLeft - 4, RowHeight}, h);
    }
    for (std::size_t i = 0; i + 1 < fields_.size(); ++i)
        PlaceField(*fields_[i], {i % 2 == 0 ? MinimumLeft : MaximumLeft, RangeY(i / 2), FieldWidth, RowHeight}, h);
    PlaceField(*fields_.back(), {MinimumLeft, RangeY(RecordFilterValueRowCount - 1), MaximumLeft + FieldWidth - MinimumLeft,
                                 RowHeight},
               h);
    RefreshRows();
    UpdateInputs();
}

void RecordFilterPanel::LayoutModeOptions(const float h)
{
    // Same look as the choice rows: label on the left, tabs at the right end of the column over a rule.
    for (std::size_t index = 0; index < modeOptionRows_.size(); ++index)
    {
        const auto &row = modeOptionRows_[index];
        const float top = ModeOptionY(index);
        Place(*row.label, {0, top, ColumnWidth - 160, ChoiceHeight}, h);
        float right = ColumnWidth;
        float tabsLeft = right;
        for (std::size_t item = row.tabs.size(); item-- > 0;)
        {
            auto &tab = *row.tabs[item];
            const float width = std::max(EstimateWidth(tab.GetComponent<TextVisualComponent>()->Text(), 12) + 4, 18.0F);
            Place(tab, {right - width, top, width, TabHeight}, h);
            tabsLeft = right - width;
            right -= width + TabGap;
        }
        Place(*row.rule, {tabsLeft, top + TabHeight - 1, ColumnWidth - tabsLeft, 1}, h);
    }
}

void RecordFilterPanel::UpdateInputs()
{
    for (std::size_t i = 0; i < inputs_.size(); ++i)
    {
        if (!inputs_[i])
            continue;
        PlaceTextInput(fonts_, *inputs_[i], *fields_[i], *canvas_, height_, modal_->Scale(), true);
        inputs_[i]->SetVisible(IsVisible());
    }
}

void RecordFilterPanel::RefreshTexts()
{
    if (!canvas_ || !optionsHeading_)
        return;
    modal_->SetTexts(texts_->Get("RecordFilter.title"), texts_->Get("RecordFilter.reset"),
                    texts_->Get("RecordFilter.cancel"), texts_->Get("RecordFilter.apply"));
    SetText(fonts_, *optionsHeading_, texts_->Get("RecordFilter.options"));
    SetText(fonts_, *rangesHeading_, texts_->Get("RecordFilter.ranges"));
    SetText(fonts_, *resultsHeading_, texts_->Get("RecordFilter.results"));
    SetText(fonts_, *minimum_, texts_->Get("RecordFilter.minimum"));
    SetText(fonts_, *maximum_, texts_->Get("RecordFilter.maximum"));
    const std::array<std::wstring, 3> flagItems{std::wstring{texts_->Get("RecordFilter.any")},
                                                std::wstring{texts_->Get("RecordFilter.on")},
                                                std::wstring{texts_->Get("RecordFilter.off")}};
    const std::array<std::wstring, 3> unitItems{flagItems[0], L"x", L"BPM"};
    for (std::size_t i = 0; i < ChoiceCount; ++i)
    {
        SetText(fonts_, *choiceLabels_[i], texts_->Get(ChoiceKeys[i]));
        const auto &items = i == RecordFilterFlagCount ? unitItems : flagItems;
        for (std::size_t item = 0; item < 3; ++item)
            SetText(fonts_, *choices_[i][item], items[item]);
    }
    for (std::size_t index = 0; index < modeOptionRows_.size(); ++index)
    {
        const auto &definition = modeOptions_[index];
        const auto &row = modeOptionRows_[index];
        // The option's name as Play options shows it (ModeOptionDefinition::textKey).
        const auto label = "PlayOptions." + definition.textKey;
        SetText(fonts_, *row.label, texts_->Get(label));
        SetText(fonts_, *row.tabs.front(), flagItems[0]);
        for (std::size_t item = 1; item < row.tabs.size(); ++item)
            SetText(fonts_, *row.tabs[item], std::to_wstring(definition.minimum + static_cast<int>(item) - 1));
    }
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
        SetText(fonts_, *rowLabels_[row], texts_->Get(RowKeys[row]));
    modal_->SetStatus(!error_ ? std::wstring{}
                             : std::wstring{texts_->Get("RecordFilter.error")} +
                                   song_select::DecodeDisplayText(*error_));
    if (IsVisible())
        Layout();
}

void RecordFilterPanel::RefreshValues()
{
    for (std::size_t i = 0; i < inputs_.size(); ++i)
    {
        SetFieldText(fonts_, *fields_[i], inputs_[i] ? std::wstring_view{} : std::wstring_view{draft_.values[i]}, true);
        if (inputs_[i])
            inputs_[i]->SetText(draft_.values[i]);
    }
    RefreshRows();
}

void RecordFilterPanel::RefreshRows()
{
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
        SetSwitch(*switches_[row], draft_.IsRowOn(row), draft_.HasValue(row));
    for (std::size_t i = 0; i < ChoiceCount; ++i)
        for (std::size_t item = 0; item < 3; ++item)
            SetTabSelected(*choices_[i][item], draft_.choices[i] == item);
    for (std::size_t index = 0; index < modeOptionRows_.size(); ++index)
    {
        const auto tab = ModeOptionTab(modeOptions_[index]);
        const auto &tabs = modeOptionRows_[index].tabs;
        for (std::size_t item = 0; item < tabs.size(); ++item)
            SetTabSelected(*tabs[item], tab == item);
    }
    for (std::size_t i = 0; i < fields_.size(); ++i)
        StyleField(*fields_[i], inputs_[i] && inputs_[i]->HasFocus(), true);
}

void RecordFilterPanel::SynchronizeText()
{
    bool changed = false;
    for (std::size_t i = 0; i < inputs_.size(); ++i)
    {
        if (!inputs_[i])
            continue;
        std::optional<std::wstring> text = inputs_[i]->TakeText();
        if (!text)
            continue;
        draft_.SetValue(i, std::move(*text));
        changed = true;
    }
    if (changed)
        RefreshRows();
}

void RecordFilterPanel::TryApply()
{
    for (auto &input : inputs_)
        if (input)
            input->Blur();
    SynchronizeText();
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
    for (auto &input : inputs_)
        if (input)
            input->Blur();
    draft_ = {};
    error_.reset();
    RefreshValues();
    RefreshTexts();
}

bool RecordFilterPanel::ProcessAction(const Action &action)
{
    if (!IsVisible() || action.Type() != ActionType::Clicked)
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
    for (std::size_t i = 0; i < ChoiceCount; ++i)
        for (std::size_t item = 0; item < 3; ++item)
            if (action.source == choices_[i][item]->Id())
            {
                draft_.choices[i] = item;
                RefreshRows();
                return true;
            }
    for (std::size_t index = 0; index < modeOptionRows_.size(); ++index)
    {
        const auto &tabs = modeOptionRows_[index].tabs;
        for (std::size_t item = 0; item < tabs.size(); ++item)
            if (action.source == tabs[item]->Id())
            {
                draft_.modeOptions[modeOptions_[index].key] = item;
                RefreshRows();
                return true;
            }
    }
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
        if (action.source == switches_[row]->Id())
        {
            SynchronizeText();
            if (draft_.ToggleRow(row))
                RefreshRows();
            return true;
        }
    return false;
}

void RecordFilterPanel::ProcessInput(const InputState &input)
{
    if (!IsVisible())
        return;
    UpdateInputs();
    SynchronizeText();
    bool focus = false, submit = false, cancel = false;
    for (auto &field : inputs_)
        if (field)
        {
            focus = field->HasFocus() || focus;
            submit = field->TakeSubmit() || submit;
            cancel = field->TakeCancel() || cancel;
        }
    RefreshRows();
    if (cancel || (!focus && input.WasKeyPressed(VK_ESCAPE)))
        Close();
    else if (submit || (!focus && input.WasKeyPressed(VK_RETURN)))
        TryApply();
}

std::optional<RecordFilter> RecordFilterPanel::TakeApplied()
{
    return std::exchange(applied_, std::nullopt);
}

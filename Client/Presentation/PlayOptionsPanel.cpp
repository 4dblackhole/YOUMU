#include "PlayOptionsPanel.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiKit.h"
#include <algorithm>
#include <charconv>
#include <format>
#include <utility>
#include <variant>

using namespace PhantomCore;
using namespace ui_modal;

namespace
{
    constexpr float Width = 960;
    constexpr std::array FieldKeys{"scrollSpeed", "accelerate", "judgeLevel", "seed", "probability"};
    constexpr std::array FlagKeys{"mirror", "random", "ignoreScroll", "metronome", "musicPitch", "hitPitch",
                                  "overrideJudge"};
    constexpr std::array GroupKeys{"difficultyGroup", "layoutGroup", "assistGroup"};
    // The number the field holds, or why its text is not one.
    template <class T> std::variant<T, std::string> Number(const std::wstring &value)
    {
        std::string ascii;
        for (const auto ch : value)
        {
            if (ch > 127)
                return "Enter an ASCII number (decimal point: .).";
            ascii.push_back(static_cast<char>(ch));
        }
        T number{};
        const auto parsed = std::from_chars(ascii.data(), ascii.data() + ascii.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != ascii.data() + ascii.size())
            return "Enter a valid number (decimal point: .).";
        return number;
    }
    // The text JudgeLevel's constructor throws for a value it does not take.
    constexpr const char *InvalidJudgeLevel = "JudgeLevel must be 1.00..100.00 in steps of 0.01.";
    [[nodiscard]] std::wstring Wide(const std::string_view text)
    {
        return {text.begin(), text.end()};
    }
    [[nodiscard]] std::size_t GaugeIndex(const HpGaugeKind kind) noexcept
    {
        const auto found = std::ranges::find(HpGauges, kind, &HpGaugeDescription::kind);
        return found == HpGauges.end() ? 0 : static_cast<std::size_t>(found - HpGauges.begin());
    }
} // namespace

PlayOptionsPanel::PlayOptionsPanel(Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                                   const UiTheme &theme, ScreenVisual2DManager *visuals)
    : theme_(theme), modal_(canvas, skin, theme, {"PlayOptions", Width, false, false,
                                                  Borrowed<ScreenVisual2DManager>(visuals)}), canvas_(canvas),
      texts_(texts), visuals_(visuals)
{
    auto &body = modal_.Body();
    for (std::size_t i = 0; i < headings_.size(); ++i)
        headings_[i] = CreateText(theme_->Fonts(), body, "PlayOptions.Group." + std::to_string(i), 14, 900, Ink);
    for (std::size_t i = 0; i < columnRules_.size(); ++i)
        columnRules_[i] = CreateRule(body, "PlayOptions.ColumnRule." + std::to_string(i));
    for (std::size_t i = 0; i < subRules_.size(); ++i)
    {
        subRules_[i] = CreateRule(body, "PlayOptions.SubRule." + std::to_string(i));
        subRules_[i]->GetComponent<SpriteVisualComponent>()->SetStyle(
            {FieldLine, FieldLine, FieldLine, FieldLine});
    }
    const std::vector<Tab> unitTabs{{L"x", UnitTabWidths[0]}, {L"BPM", UnitTabWidths[1]}};
    unitTabs_ = ui_kit::Tabs(theme_->FormTabs(), body, UnitTabGap, "PlayOptions.Unit");
    ui_kit::TabsOf(*unitTabs_).SetTabs(unitTabs);
    rateUnitTabs_ = ui_kit::Tabs(theme_->FormTabs(), body, UnitTabGap, "PlayOptions.RateUnit");
    ui_kit::TabsOf(*rateUnitTabs_).SetTabs(unitTabs);
    rateRange_ = CreateText(theme_->Fonts(), body, "PlayOptions.accelerate.Range", 12, 600, Caption);
    rateMore_ = CreateButton(body, {}, L"", "PlayOptions.accelerate.More");
    rateMore_->GetComponent<SpriteVisualComponent>()->SetStyle(
        {{1, 1, 1, 0}, ui_colors::Rgb(0xFFFFFF, .8F), ui_colors::Rgb(0xE6EEFC), {1, 1, 1, 0}});
    rateMoreImage_ = LeaseIcon(visuals, skin, L"Icons.plus");
    rateMoreIcon_ = CreateIcon(*rateMore_, "Icon", rateMoreImage_.Get(), BrandText);
    judgeUnit_ = CreateText(theme_->Fonts(), body, "PlayOptions.judgeLevel.Unit", 13, 400, Caption);
    probabilityUnit_ = CreateText(theme_->Fonts(), body, "PlayOptions.probability.Unit", 13, 400, Caption);
    SetText(theme_->Fonts(), *probabilityUnit_, L"%");
    gaugeLabel_ = CreateText(theme_->Fonts(), body, "PlayOptions.HpGauge.Label", 13, 600, Ink);
    gaugeClear_ = CreateText(theme_->Fonts(), body, "PlayOptions.HpGauge.Clear", 12, 600, Caption);
    std::vector<std::wstring> gauges;
    for (const auto &gauge : HpGauges)
        gauges.push_back(Wide(gauge.name));
    gauge_ = ui_kit::Dropdown(theme_->FormDropdown(), body, {}, std::move(gauges), "PlayOptions.HpGauge");
    gauge_->SetZIndex(20);
    gauge_->GetComponent<SpriteVisualComponent>()->SetStyle(
        {ui_colors::Rgb(0xFFFFFF, .74F), ui_colors::White, ui_colors::White, ui_colors::Rgb(0xFFFFFF, .74F)});
    // The mode option rows are made by Open for the mode it is given (ShowModeOptions).
    for (std::size_t i = 0; i < fields_.size(); ++i)
    {
        const auto name = std::string("PlayOptions.") + FieldKeys[i];
        labels_[i] = CreateText(theme_->Fonts(), body, name + ".Label", 13, 600, Ink);
        // Every field holds a number (the seed is a uint64), so all show the number face.
        fields_[i] = CreateField(*theme_, body, name + ".Field", true);
    }
    labels_[Judge]->SetVisible(false); // The override switch names the JudgeLevel box.
    for (std::size_t i = 0; i < flags_.size(); ++i)
    {
        auto &flag = flags_[i];
        flag.row = CreateButton(body, {}, L"", std::string("PlayOptions.") + FlagKeys[i]);
        flag.row->GetComponent<SpriteVisualComponent>()->SetStyle({{1, 1, 1, 0}, {1, 1, 1, 0}, {1, 1, 1, 0}, {1, 1, 1,
                0}});
        flag.label = CreateText(theme_->Fonts(), *flag.row, "Label", 14, 600, Ink);
        flag.toggle = ui_kit::Switch(*theme_, *flag.row, {}, "Switch");
        flag.rule = CreateRule(*flag.row, "Rule");
    }
    Dismiss();
    RefreshTexts();
}

bool &PlayOptionsPanel::FlagValue(const Flag flag)
{
    switch (flag)
    {
    case Mirror: return draft_.mirror;
    case Random: return draft_.random.enabled;
    case IgnoreScroll: return draft_.ignoreScrollEffects;
    case Metronome: return draft_.metronome;
    case MusicPitch: return draft_.preserveMusicPitch;
    case HitPitch: return draft_.preserveHitSoundPitch;
    case OverrideJudge: return overrideJudge_;
    default: throw std::logic_error("Unknown play option flag.");
    }
}

void PlayOptionsPanel::SetFlag(const Flag flag, const bool value)
{
    FlagValue(flag) = value;
    ui_kit::ShowSwitch(*flags_[flag].toggle, value, true);
}

void PlayOptionsPanel::ShowModeOptions(std::vector<ModeOptionDefinition> modeOptions)
{
    const bool same = std::ranges::equal(modeOptions, modeOptionRows_, {}, {}, &ModeOptionRow::definition);
    if (same)
        return;
    RemoveModeOptionRows();
    auto &body = modal_.Body();
    for (auto &definition : modeOptions)
    {
        ModeOptionRow row;
        const auto name = "PlayOptions." + ModeOptionNodeName(definition.key); // PlayOptions.MaxStrokes
        row.label = Borrowed<Visual2DNode>(CreateText(theme_->Fonts(), body, name + ".Label", 13, 600, Ink));
        row.range = Borrowed<Visual2DNode>(CreateText(theme_->Fonts(), body, name + ".Range", 12, 600, Caption));
        std::vector<Tab> values;
        for (int value = definition.minimum; value <= definition.maximum; ++value)
            values.push_back({std::to_wstring(value), ModeTabWidth});
        row.tabs = Borrowed<Visual2DNode>(ui_kit::Tabs(theme_->FormTabs(), body, ModeTabGap, name + ".Tabs"));
        ui_kit::TabsOf(*row.tabs).SetTabs(std::move(values));
        row.definition = std::move(definition);
        modeOptionRows_.push_back(std::move(row));
    }
}

void PlayOptionsPanel::RemoveModeOptionRows() noexcept
{
    // The rows end their borrows before their nodes go.
    std::vector<NodeId> ids;
    for (const auto &row : modeOptionRows_)
        ids.insert(ids.end(), {row.label->Id(), row.range->Id(), row.tabs->Id()});
    modeOptionRows_.clear();
    auto &body = modal_.Body();
    for (const NodeId id : ids)
        static_cast<void>(body.RemoveChild(id));
}

void PlayOptionsPanel::Open(const PlayOptions &options, std::vector<ModeOptionDefinition> modeOptions)
{
    ShowModeOptions(std::move(modeOptions));
    draft_ = options;
    overrideJudge_ = options.judgeLevel.has_value();
    applied_.reset();
    error_.clear();
    errorField_.reset();
    rateExpanded_ = false;
    modal_.SetVisible(true);
    RefreshValues();
    RefreshTexts();
    Layout();
}

void PlayOptionsPanel::Reset()
{
    draft_ = {};
    overrideJudge_ = rateExpanded_ = false;
    error_.clear();
    errorField_.reset();
    ui_kit::DropdownOf(*gauge_).Close();
    RefreshValues();
    RefreshTexts();
    Layout();
}

void PlayOptionsPanel::RefreshValues()
{
    numbers_ = {std::format(L"{:g}", draft_.scrollSpeed), std::format(L"{:g}", draft_.accelerate),
                std::format(L"{:.2f}", draft_.judgeLevel.value_or(JudgeLevel{}).Value()),
                std::to_wstring(draft_.random.seed), std::format(L"{:g}", draft_.random.attemptProbability * 100)};
    ShowNumbers();
    ui_kit::DropdownOf(*gauge_).SetSelectedIndex(GaugeIndex(draft_.hpGauge));
    for (std::size_t i = 0; i < flags_.size(); ++i)
        ui_kit::ShowSwitch(*flags_[i].toggle, FlagValue(static_cast<Flag>(i)), true);
}

void PlayOptionsPanel::SynchronizeText()
{
    for (std::size_t i = 0; i < fields_.size(); ++i)
        numbers_[i] = FieldInput(*fields_[i]).Text();
}

void PlayOptionsPanel::ShowNumbers()
{
    for (std::size_t i = 0; i < fields_.size(); ++i)
        SetFieldText(*fields_[i], numbers_[i]);
}

bool PlayOptionsPanel::AnyFieldFocused()
{
    return std::ranges::any_of(fields_, [](const Borrowed<Visual2DNode> &field) {
        return FieldInput(*field).HasKeyboardFocus();
    });
}

std::optional<NodeId> PlayOptionsPanel::TakeFocusRequest()
{
    return std::exchange(focusRequest_, std::nullopt);
}

void PlayOptionsPanel::Close()
{
    if (!IsVisible())
        return;
    ui_kit::DropdownOf(*gauge_).Close();
    SynchronizeText();
    auto candidate = draft_;
    // Each assignment is checked at once so that a domain problem names the edited field.
    Field field = Speed;
    const auto problem = [&]() -> std::optional<std::string> {
        auto speed = Number<double>(numbers_[field]);
        if (auto *invalid = std::get_if<std::string>(&speed))
            return std::move(*invalid);
        candidate.scrollSpeed = std::get<double>(speed);
        if (auto invalid = candidate.Problem())
            return invalid;
        field = Rate;
        auto rate = Number<double>(numbers_[field]);
        if (auto *invalid = std::get_if<std::string>(&rate))
            return std::move(*invalid);
        candidate.accelerate = std::get<double>(rate);
        if (auto invalid = candidate.Problem())
            return invalid;
        field = Seed;
        auto seed = Number<std::uint64_t>(numbers_[field]);
        if (auto *invalid = std::get_if<std::string>(&seed))
            return std::move(*invalid);
        candidate.random.seed = std::get<std::uint64_t>(seed);
        field = Probability;
        auto probability = Number<double>(numbers_[field]);
        if (auto *invalid = std::get_if<std::string>(&probability))
            return std::move(*invalid);
        candidate.random.attemptProbability = std::get<double>(probability) / 100;
        if (auto invalid = candidate.Problem())
            return invalid;
        field = Judge;
        candidate.judgeLevel = std::nullopt;
        if (!overrideJudge_)
            return std::nullopt;
        auto level = Number<double>(numbers_[field]);
        if (auto *invalid = std::get_if<std::string>(&level))
            return std::move(*invalid);
        if (!JudgeLevel::IsValid(std::get<double>(level)))
            return InvalidJudgeLevel;
        candidate.judgeLevel = JudgeLevel{std::get<double>(level)};
        return std::nullopt;
    }();
    if (!problem)
    {
        applied_ = candidate;
        Dismiss();
        return;
    }
    error_ = *problem;
    errorField_ = field;
    RefreshTexts();
    Layout();
    for (const auto &child : fields_[field]->Children())
        if (child->GetComponent<TextFieldComponent>() != nullptr)
            focusRequest_ = child->Id();
}

void PlayOptionsPanel::Dismiss() noexcept
{
    // Hiding the modal hides its fields; the Scene's keyboard router then drops a field's focus.
    ui_kit::DropdownOf(*gauge_).Close();
    modal_.SetVisible(false);
}

void PlayOptionsPanel::RefreshTexts()
{
    const auto get = [this](std::string_view key) { return texts_->Get(std::string("PlayOptions.") + std::string(key)); };
    modal_.SetTexts(get("title"), get("reset"), {}, get("done"));
    for (std::size_t i = 0; i < headings_.size(); ++i)
        SetText(theme_->Fonts(), *headings_[i], get(GroupKeys[i]));
    for (std::size_t i = 0; i < labels_.size(); ++i)
        SetText(theme_->Fonts(), *labels_[i], get(FieldKeys[i]));
    for (std::size_t i = 0; i < flags_.size(); ++i)
        SetText(theme_->Fonts(), *flags_[i].label, get(FlagKeys[i]));
    SetText(theme_->Fonts(), *rateRange_,
            get(draft_.accelerateUnit == PlayOptions::ScrollUnit::Bpm ? "accelerateBpmRange" : "accelerateRange"));
    SetText(theme_->Fonts(), *judgeUnit_, get("judgeRange"));
    SetText(theme_->Fonts(), *gaugeLabel_, get("hpGauge"));
    for (const auto &row : modeOptionRows_)
    {
        SetText(theme_->Fonts(), *row.label, get(row.definition.textKey));
        SetText(theme_->Fonts(), *row.range, get(row.definition.textKey + "Range"));
    }
    const auto *gauge = FindHpGauge(draft_.hpGauge);
    SetText(theme_->Fonts(), *gaugeClear_, texts_->Format("PlayOptions.clear", std::format(L"{:g}",
            gauge ? gauge->clearPercent : 0.0)));
    if (errorField_)
    {
        const std::wstring detail(error_.begin(), error_.end()); // Existing numeric/domain diagnostics are ASCII.
        modal_.SetStatus(texts_->Format("PlayOptions.invalidValue", get(FieldKeys.at(*errorField_)), detail));
    }
    else
        modal_.SetStatus({});
}

bool PlayOptionsPanel::ProcessAction(const Action &action)
{
    if (!IsVisible() || !modal_.Owns(action.source))
        return false;
    SynchronizeText();
    // A click into a field closes the gauge list; Enter or Escape in a field closes the panel like Done.
    if (const auto request = FieldRequestOf(fields_, action))
    {
        if (action.FocusGained().value_or(false))
            ui_kit::DropdownOf(*gauge_).Close();
        if (*request != FieldRequest::None)
            Close();
        return true;
    }
    if (const auto selected = action.SelectedIndex(); selected && action.source == gauge_->Id())
    {
        if (*selected < HpGauges.size())
            draft_.hpGauge = HpGauges[*selected].kind;
        RefreshTexts();
        return true;
    }
    if (ProcessChoice(action))
        return true;
    if (action.Type() != ActionType::Clicked)
        return false;
    if (modal_.IsPrimary(action.source))
    {
        Close();
        return true;
    }
    if (modal_.IsReset(action.source))
    {
        Reset();
        return true;
    }
    for (std::size_t i = 0; i < flags_.size(); ++i)
        if (action.source == flags_[i].row->Id())
        {
            ToggleFlag(i);
            return true;
        }
    if (action.source == rateMore_->Id())
    {
        rateExpanded_ = !rateExpanded_;
        Layout();
        return true;
    }
    return false;
}

void PlayOptionsPanel::ToggleFlag(const std::size_t index)
{
    const auto flag = static_cast<Flag>(index);
    SetFlag(flag, !FlagValue(flag));
    Layout();
}

bool PlayOptionsPanel::ProcessChoice(const Action &action)
{
    const std::optional<std::size_t> tab = action.SelectedIndex();
    if (tab && action.source == unitTabs_->Id())
    {
        draft_.scrollUnit = *tab == 1 ? PlayOptions::ScrollUnit::Bpm : PlayOptions::ScrollUnit::Multiplier;
        Layout();
        return true;
    }
    // Accelerate as a multiplier or as a target BPM that each chart divides by its base BPM.
    if (tab && action.source == rateUnitTabs_->Id())
    {
        draft_.accelerateUnit = *tab == 1 ? PlayOptions::ScrollUnit::Bpm : PlayOptions::ScrollUnit::Multiplier;
        RefreshTexts();
        Layout();
        return true;
    }
    for (const auto &row : modeOptionRows_)
        if (tab && action.source == row.tabs->Id())
        {
            draft_.modeOptions.Set(row.definition.key, row.definition.minimum + static_cast<int>(*tab));
            Layout();
            return true;
        }
    // The switch turned itself over; the draft decides, and the switch shows the draft again.
    for (std::size_t i = 0; i < flags_.size(); ++i)
        if (action.source == flags_[i].toggle->Id())
        {
            ToggleFlag(i);
            return true;
        }
    return false;
}

void PlayOptionsPanel::ProcessInput(const InputState &input, const KeyboardResult &keys)
{
    if (!IsVisible())
        return;
    SynchronizeText();
    for (std::size_t i = 0; i < fields_.size(); ++i)
        StyleField(*fields_[i], true);
    // F2 restores the defaults like Reset, and F1 closes the panel it opened (osu!'s mod select keys).
    if (ScreenKeyPressed(input, keys, VK_F2))
        Reset();
    // Enter and Esc are the close buttons' clicks (the primary action closes the panel too).
    if (const auto click = modal_.KeyClick(input, keys))
        static_cast<void>(ProcessAction(*click));
    else if (ScreenKeyPressed(input, keys, VK_F1))
        Close();
}

std::optional<PlayOptions> PlayOptionsPanel::TakeApplied()
{
    return std::exchange(applied_, std::nullopt);
}

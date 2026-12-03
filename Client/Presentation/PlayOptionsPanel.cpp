#include "PlayOptionsPanel.h"
#include "Presentation/UiDropdown.h"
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
    constexpr std::array FlagKeys{"mirror", "random", "ignoreScroll", "metronome", "musicPitch", "hitPitch", "overrideJudge"};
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

void PlayOptionsPanel::Initialize(Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                                  IWindowControl *window, ScreenVisual2DManager *visuals)
{
    canvas_ = &canvas;
    texts_ = &texts;
    visuals_ = visuals;
    modal_.Create(canvas, skin, {"PlayOptions", Width, false, false, visuals});
    auto &body = modal_.Body();
    for (std::size_t i = 0; i < headings_.size(); ++i)
        headings_[i] = &CreateText(fonts_, body, "PlayOptions.Group." + std::to_string(i), 14, 900, Ink);
    for (std::size_t i = 0; i < columnRules_.size(); ++i)
        columnRules_[i] = &CreateRule(body, "PlayOptions.ColumnRule." + std::to_string(i));
    for (std::size_t i = 0; i < subRules_.size(); ++i)
    {
        subRules_[i] = &CreateRule(body, "PlayOptions.SubRule." + std::to_string(i));
        subRules_[i]->GetComponent<SpriteVisualComponent>()->SetStyle(
            {FieldLine, FieldLine, FieldLine, FieldLine});
    }
    units_[0] = &CreateTab(fonts_, body, "PlayOptions.Unit.0", L"x", 13);
    units_[1] = &CreateTab(fonts_, body, "PlayOptions.Unit.1", L"BPM", 13);
    rateUnits_[0] = &CreateTab(fonts_, body, "PlayOptions.RateUnit.0", L"x", 13);
    rateUnits_[1] = &CreateTab(fonts_, body, "PlayOptions.RateUnit.1", L"BPM", 13);
    rateRange_ = &CreateText(fonts_, body, "PlayOptions.accelerate.Range", 12, 600, Caption);
    rateMore_ = &CreateButton(body, {}, L"", "PlayOptions.accelerate.More");
    rateMore_->GetComponent<SpriteVisualComponent>()->SetStyle(
        {{1, 1, 1, 0}, ui_colors::Rgb(0xFFFFFF, .8F), ui_colors::Rgb(0xE6EEFC), {1, 1, 1, 0}});
    rateMoreIcon_ = &CreateIcon(*rateMore_, "Icon", visuals, skin, L"Icons.plus", BrandText);
    judgeUnit_ = &CreateText(fonts_, body, "PlayOptions.judgeLevel.Unit", 13, 400, Caption);
    probabilityUnit_ = &CreateText(fonts_, body, "PlayOptions.probability.Unit", 13, 400, Caption);
    SetText(fonts_, *probabilityUnit_, L"%");
    gaugeLabel_ = &CreateText(fonts_, body, "PlayOptions.HpGauge.Label", 13, 600, Ink);
    gaugeClear_ = &CreateText(fonts_, body, "PlayOptions.HpGauge.Clear", 12, 600, Caption);
    std::vector<std::wstring> gauges;
    for (const auto &gauge : HpGauges)
        gauges.push_back(Wide(gauge.name));
    gauge_ = &CreateDropdown(fonts_, body, {}, std::move(gauges), "PlayOptions.HpGauge");
    gauge_->SetZIndex(20);
    gauge_->GetComponent<SpriteVisualComponent>()->SetStyle(
        {ui_colors::Rgb(0xFFFFFF, .74F), ui_colors::White, ui_colors::White, ui_colors::Rgb(0xFFFFFF, .74F)});
    RequireDropdown(*gauge_).SetValueStyle(14, 600, Ink);
    // The mode option rows are made by Open for the mode it is given (ShowModeOptions).
    modeOptionRows_.clear();
    for (std::size_t i = 0; i < fields_.size(); ++i)
    {
        const auto name = std::string("PlayOptions.") + FieldKeys[i];
        labels_[i] = &CreateText(fonts_, body, name + ".Label", 13, 600, Ink);
        // Every field holds a number (the seed is a uint64), so all show the number face.
        fields_[i] = &CreateField(fonts_, body, name + ".Field", true);
        if (!window)
            continue;
        inputs_[i] = window->CreateTextInput();
        if (!inputs_[i])
            throw std::runtime_error("Cannot create play option input.");
        inputs_[i]->SetColors(0x16294A, 0xFFFFFF);
    }
    labels_[Judge]->SetVisible(false); // The override switch names the JudgeLevel box.
    for (std::size_t i = 0; i < flags_.size(); ++i)
    {
        auto &flag = flags_[i];
        flag.row = &CreateButton(body, {}, L"", std::string("PlayOptions.") + FlagKeys[i]);
        flag.row->GetComponent<SpriteVisualComponent>()->SetStyle({{1, 1, 1, 0}, {1, 1, 1, 0}, {1, 1, 1, 0}, {1, 1, 1, 0}});
        flag.label = &CreateText(fonts_, *flag.row, "Label", 14, 600, Ink);
        flag.toggle = &CreateSwitch(*flag.row, "Switch");
        flag.rule = &CreateRule(*flag.row, "Rule");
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
    SetSwitch(*flags_[flag].toggle, value, true);
}

void PlayOptionsPanel::ShowModeOptions(std::vector<ModeOptionDefinition> modeOptions)
{
    const bool same = std::ranges::equal(modeOptions, modeOptionRows_, {}, {}, &ModeOptionRow::definition);
    if (same || !canvas_)
        return;
    RemoveModeOptionRows();
    auto &body = modal_.Body();
    for (auto &definition : modeOptions)
    {
        ModeOptionRow row;
        const auto name = "PlayOptions." + ModeOptionNodeName(definition.key); // PlayOptions.MaxStrokes
        row.label = &CreateText(fonts_, body, name + ".Label", 13, 600, Ink);
        row.range = &CreateText(fonts_, body, name + ".Range", 12, 600, Caption);
        for (int value = definition.minimum; value <= definition.maximum; ++value)
            row.tabs.push_back(&CreateTab(fonts_, body, name + "." + std::to_string(value), std::to_wstring(value), 13));
        row.definition = std::move(definition);
        modeOptionRows_.push_back(std::move(row));
    }
}

void PlayOptionsPanel::RemoveModeOptionRows() noexcept
{
    if (canvas_)
    {
        auto &body = modal_.Body();
        for (const auto &row : modeOptionRows_)
        {
            static_cast<void>(body.RemoveChild(row.label->Id()));
            static_cast<void>(body.RemoveChild(row.range->Id()));
            for (const auto *tab : row.tabs)
                static_cast<void>(body.RemoveChild(tab->Id()));
        }
    }
    modeOptionRows_.clear();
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
    for (auto &input : inputs_)
        if (input)
            input->Blur();
    draft_ = {};
    overrideJudge_ = rateExpanded_ = false;
    error_.clear();
    errorField_.reset();
    RequireDropdown(*gauge_).Collapse();
    RefreshValues();
    RefreshTexts();
    Layout();
}

void PlayOptionsPanel::RefreshValues()
{
    numbers_ = {std::format(L"{:g}", draft_.scrollSpeed), std::format(L"{:g}", draft_.accelerate),
                std::format(L"{:.2f}", draft_.judgeLevel.value_or(JudgeLevel{}).Value()),
                std::to_wstring(draft_.random.seed), std::format(L"{:g}", draft_.random.attemptProbability * 100)};
    for (std::size_t i = 0; i < inputs_.size(); ++i)
        if (inputs_[i])
            inputs_[i]->SetText(numbers_[i]);
    RequireDropdown(*gauge_).SetSelectedIndex(GaugeIndex(draft_.hpGauge));
    for (std::size_t i = 0; i < flags_.size(); ++i)
        SetSwitch(*flags_[i].toggle, FlagValue(static_cast<Flag>(i)), true);
}

void PlayOptionsPanel::SynchronizeText()
{
    for (std::size_t i = 0; i < inputs_.size(); ++i)
    {
        if (!inputs_[i])
            continue;
        if (std::optional<std::wstring> text = inputs_[i]->TakeText())
            numbers_[i] = std::move(*text);
    }
}

void PlayOptionsPanel::Close()
{
    if (!IsVisible())
        return;
    RequireDropdown(*gauge_).Collapse();
    for (auto &input : inputs_)
        if (input)
            input->Blur();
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
    if (inputs_[field])
        inputs_[field]->Focus(true);
}

void PlayOptionsPanel::Dismiss() noexcept
{
    for (auto &input : inputs_)
        if (input)
            input->SetVisible(false);
    if (gauge_)
        RequireDropdown(*gauge_).Collapse();
    modal_.SetVisible(false);
}

void PlayOptionsPanel::Shutdown() noexcept
{
    Dismiss();
    for (auto &input : inputs_)
        input.reset();
    modal_.Forget();
    // The Canvas that owns the mode option nodes is going away with the others; only the pointers are dropped.
    modeOptionRows_.clear();
    canvas_ = nullptr;
    texts_ = nullptr;
    gauge_ = nullptr;
    applied_.reset();
}

void PlayOptionsPanel::RefreshTexts()
{
    if (!canvas_ || !gauge_)
        return;
    const auto get = [this](std::string_view key) { return texts_->Get(std::string("PlayOptions.") + std::string(key)); };
    modal_.SetTexts(get("title"), get("reset"), {}, get("done"));
    for (std::size_t i = 0; i < headings_.size(); ++i)
        SetText(fonts_, *headings_[i], get(GroupKeys[i]));
    for (std::size_t i = 0; i < labels_.size(); ++i)
        SetText(fonts_, *labels_[i], get(FieldKeys[i]));
    for (std::size_t i = 0; i < flags_.size(); ++i)
        SetText(fonts_, *flags_[i].label, get(FlagKeys[i]));
    SetText(fonts_, *rateRange_, get(draft_.accelerateUnit == PlayOptions::ScrollUnit::Bpm ? "accelerateBpmRange" : "accelerateRange"));
    SetText(fonts_, *judgeUnit_, get("judgeRange"));
    SetText(fonts_, *gaugeLabel_, get("hpGauge"));
    for (const auto &row : modeOptionRows_)
    {
        SetText(fonts_, *row.label, get(row.definition.textKey));
        SetText(fonts_, *row.range, get(row.definition.textKey + "Range"));
    }
    const auto *gauge = FindHpGauge(draft_.hpGauge);
    SetText(fonts_, *gaugeClear_, texts_->Format("PlayOptions.clear", std::format(L"{:g}", gauge ? gauge->clearPercent : 0.0)));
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
    if (const auto selected = action.SelectedIndex(); selected && action.source == gauge_->Id())
    {
        if (*selected < HpGauges.size())
            draft_.hpGauge = HpGauges[*selected].kind;
        RefreshTexts();
        return true;
    }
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
    for (std::size_t i = 0; i < units_.size(); ++i)
        if (action.source == units_[i]->Id())
        {
            draft_.scrollUnit = i == 1 ? PlayOptions::ScrollUnit::Bpm : PlayOptions::ScrollUnit::Multiplier;
            Layout();
            return true;
        }
    // Accelerate as a multiplier or as a target BPM that each chart divides by its base BPM.
    for (std::size_t i = 0; i < rateUnits_.size(); ++i)
        if (action.source == rateUnits_[i]->Id())
        {
            draft_.accelerateUnit = i == 1 ? PlayOptions::ScrollUnit::Bpm : PlayOptions::ScrollUnit::Multiplier;
            RefreshTexts();
            Layout();
            return true;
        }
    for (const auto &row : modeOptionRows_)
        for (std::size_t i = 0; i < row.tabs.size(); ++i)
            if (action.source == row.tabs[i]->Id())
            {
                draft_.modeOptions.Set(row.definition.key, row.definition.minimum + static_cast<int>(i));
                Layout();
                return true;
            }
    for (std::size_t i = 0; i < flags_.size(); ++i)
    {
        const bool row = action.source == flags_[i].row->Id();
        if (!row && action.source != flags_[i].toggle->Id())
            continue;
        const auto flag = static_cast<Flag>(i);
        SetFlag(flag, !FlagValue(flag));
        Layout();
        return true;
    }
    if (action.source == rateMore_->Id())
    {
        rateExpanded_ = !rateExpanded_;
        Layout();
        return true;
    }
    for (std::size_t i = 0; i < fields_.size(); ++i)
        if (action.source == fields_[i]->Id())
        {
            RequireDropdown(*gauge_).Collapse();
            UpdateInputs();
            if (inputs_[i])
                inputs_[i]->Focus(false); // Preserve native caret/selection after its mouse click.
            return true;
        }
    return false;
}

void PlayOptionsPanel::ProcessInput(const InputState &input)
{
    if (!IsVisible())
        return;
    SynchronizeText();
    bool focused = false, submit = false, cancel = false;
    for (auto &field : inputs_)
        if (field)
        {
            focused |= field->HasFocus();
            submit |= field->TakeSubmit();
            cancel |= field->TakeCancel();
        }
    // F2 restores the defaults like Reset, and F1 closes the panel it opened (osu!'s mod select keys).
    if (input.WasKeyPressed(VK_F2))
        Reset();
    const bool closeKey = !focused && (input.WasKeyPressed(VK_ESCAPE) || input.WasKeyPressed(VK_RETURN));
    const bool shortcutClose = closeKey || input.WasKeyPressed(VK_F1);
    if (cancel || submit || shortcutClose)
    {
        Close();
        return;
    }
    UpdateInputs();
}

std::optional<PlayOptions> PlayOptionsPanel::TakeApplied()
{
    return std::exchange(applied_, std::nullopt);
}

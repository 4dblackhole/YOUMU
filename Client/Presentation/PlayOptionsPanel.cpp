#include "PlayOptionsPanel.h"
#include "Texts/PlayOptionMarks.h"
#include "Presentation/DisplayText.h"
#include "Presentation/ModePresentation.h"
#include "Presentation/NodeParts.h"
#include "Presentation/UiFormLooks.h"
#include "Presentation/UiKit.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <span>
#include <utility>

using namespace PhantomCore;
using namespace ui_modal;

namespace
{
    constexpr float Width = 760;
    constexpr std::array BoxKeys{"scrollSpeed", "accelerate", "judgeLevel", "probability"};
    constexpr std::array FlagKeys{"mirror", "random", "ignoreScroll", "metronome", "musicPitch", "hitPitch",
                                  "overrideJudge", "autoPlay"};
    // The switches' names (PlayOptions.<key>): the result screen keeps the longer pitch texts for its tooltips.
    constexpr std::array FlagTexts{"mirror", "random",   "ignoreScroll", "metronome",
                                   "bgm",    "hitsound", "judgeLevel",   "autoPlay"};
    // The cards and their skin icons: Overall Speed, Accelerate, JudgeLevel, HP, Metronome, Mirror, Random, Auto.
    constexpr std::array CardKeys{"scrollSpeed", "accelerate", "overrideJudge", "hpGauge", "metronome", "mirror",
                                  "random", "autoPlay"};
    constexpr std::array CardIcons{L"Icons.speed", L"Icons.rate", L"Icons.judge", L"Icons.heart", L"Icons.metronome",
                                   L"Icons.mirror", L"Icons.random", L"Icons.play"};
    // The cards whose name is a switch's (the whole title line turns it); the others name themselves.
    constexpr std::array<std::optional<std::size_t>, 8> CardFlags{std::nullopt, std::nullopt, 6, std::nullopt,
                                                                3,            0,            1, 7};
    // The export button beside the Auto switch: its text and, while an MP4 is made, the progress in its place.
    constexpr float ExportTextSize = 12, ExportPadding = 8;
    // The secondary button's white would not show on the white card: normal, hovered, pressed and disabled in pale blue.
    const StateColors ExportFill{{ui_colors::theme::PaleFace, ui_colors::Rgb(0xD6E4FA), ui_colors::Rgb(0xC7DAF4),
                                  ui_colors::Faded(ui_colors::theme::PaleFace, .5F)}};
    constexpr ExportProgressView::Layout ExportLayout{6, 12, 42, 48, 28};
    // The icon of a mode option card.
    constexpr const wchar_t *ModeOptionIcon = L"Icons.keys";
    // The unit tabs: BPM first, as the design draws them.
    constexpr std::size_t BpmTab = 0, MultiplierTab = 1;

    // Number box ranges. A BPM is a whole number; a multiplier keeps two places.
    constexpr NumberBoxRange SpeedMultiplier{0.05, 10.0, 0.05, 2};
    constexpr NumberBoxRange Bpm{1.0, 9999.0, 1.0, 0};
    constexpr NumberBoxRange AccelerateMultiplier{PlayOptions::MinimumAccelerate, PlayOptions::MaximumAccelerate, 0.01, 2};
    // A drag or a step moves a whole level; typing still takes two places.
    constexpr NumberBoxRange JudgeLevels{1.0, 100.0, 1.0, 2};
    constexpr NumberBoxRange Percent{0.0, 100.0, 1.0, 0};

    // The whole number 0..2^64-1 the seed field holds, or none for any other text.
    [[nodiscard]] std::optional<std::uint64_t> SeedOf(const std::wstring_view value)
    {
        std::string ascii;
        for (const auto ch : value)
        {
            if (ch > 127)
                return std::nullopt;
            ascii.push_back(static_cast<char>(ch));
        }
        std::uint64_t seed{};
        const auto parsed = std::from_chars(ascii.data(), ascii.data() + ascii.size(), seed);
        if (parsed.ec != std::errc{} || parsed.ptr != ascii.data() + ascii.size())
            return std::nullopt;
        return seed;
    }
    [[nodiscard]] std::wstring Wide(const std::string_view text)
    {
        return {text.begin(), text.end()};
    }
    // The gauges the list offers: those of the chosen gauge's set.
    [[nodiscard]] std::span<const HpGaugeKind> GaugeChoices(const HpGaugeKind chosen) noexcept
    {
        return HpGaugeSetOf(chosen).Choices();
    }
    [[nodiscard]] std::size_t GaugeIndex(const HpGaugeKind kind) noexcept
    {
        const auto choices = GaugeChoices(kind);
        const auto found = std::ranges::find(choices, kind);
        return found == choices.end() ? 0 : static_cast<std::size_t>(found - choices.begin());
    }
    // A known base BPM, or none.
    [[nodiscard]] std::optional<double> UsableBase(const std::optional<double> base) noexcept
    {
        if (!base || !std::isfinite(*base) || *base <= 0)
            return std::nullopt;
        return base;
    }
    [[nodiscard]] double Within(const NumberBoxRange &range, const double value)
    {
        return RoundToPlaces(std::clamp(value, range.minimum, range.maximum), range.decimals);
    }
    [[nodiscard]] NumberBoxComponent &BoxOf(Visual2DNode &node)
    {
        return ui_node::Require<NumberBoxComponent>(node);
    }
} // namespace

PlayOptionsPanel::PlayOptionsPanel(Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                                   const UiTheme &theme, ScreenVisual2DManager *visuals)
    : theme_(theme), modal_(canvas, skin, theme, {"PlayOptions", Width, false, false,
                                                  Borrowed<ScreenVisual2DManager>(visuals)}), canvas_(canvas),
      texts_(texts), skin_(skin), visuals_(visuals)
{
    auto &body = modal_.Body();
    const auto &fonts = theme_->Fonts();
    // Navigation: General and the selected mode's tab, then a rule before the panes.
    constexpr std::array navIcons{L"Icons.sliders", L"Icons.drum"};
    for (std::size_t i = 0; i < navTabs_.size(); ++i)
    {
        const std::string name = i == 0 ? "PlayOptions.Tab.General" : "PlayOptions.Tab.Mode";
        navTabs_[i] = Borrowed<Visual2DNode>(CreateButton(body, {}, L"", name));
        icons_.push_back(LeaseIcon(visuals, skin, navIcons[i]));
        navIcons_[i] = Borrowed<Visual2DNode>(CreateIcon(*navTabs_[i], "Icon", icons_.back().Get(), Ink));
        navLabels_[i] = Borrowed<Visual2DNode>(CreateText(fonts, *navTabs_[i], "Label", 14, 700, Ink));
    }
    navRule_ = Borrowed<Visual2DNode>(CreateRule(body, "PlayOptions.NavRule"));
    for (std::size_t i = 0; i < cards_.size(); ++i)
        cards_[i] = CreateCard(std::string("PlayOptions.") + CardKeys[i], CardIcons[i], icons_);

    // The switches: the cards' own (JudgeLevel, Metronome, Mirror, Random, Auto) and the inline ones (NSV, BGM, Hitsound).
    for (std::size_t i = 0; i < flags_.size(); ++i)
    {
        auto &flag = flags_[i];
        flag.row = Borrowed<Visual2DNode>(CreateButton(body, {}, L"", std::string("PlayOptions.") + FlagKeys[i]));
        flag.row->GetComponent<SpriteVisualComponent>()->SetStyle({{1, 1, 1, 0}, {1, 1, 1, 0}, {1, 1, 1, 0}, {1, 1, 1, 0}});
        const bool inline_ = i == Nsv || i == MusicPitch || i == HitPitch;
        flag.label = Borrowed<Visual2DNode>(CreateText(fonts, *flag.row, "Label", inline_ ? 12.0F : 14.0F,
                                                       inline_ ? 700 : 600, Ink));
        flag.toggle = Borrowed<Visual2DNode>(ui_kit::Switch(*theme_, *flag.row, {}, "Switch"));
    }
    CreateExport();
    pitchLabel_ = Borrowed<Visual2DNode>(CreateText(fonts, body, "PlayOptions.Pitch", 12, 600, Caption));

    // BPM / x tabs before the speed and Accelerate boxes.
    // The tabs' labels are the units (the texts' Common suffixes, written apart); their widths fit the default ones.
    const PlayOptionUnits units = PlayOptionUnitsOf(texts);
    const std::vector<Tab> unitTabs{{display_text::UnitOf(units.bpm), UnitTabWidths[0]},
                                    {display_text::UnitOf(units.multiplier), UnitTabWidths[1]}};
    for (std::size_t i = 0; i < unitTabs_.size(); ++i)
    {
        unitTabs_[i] = Borrowed<Visual2DNode>(
            ui_kit::Tabs(theme_->FormTabs(), body, UnitTabGap, i == 0 ? "PlayOptions.Unit" : "PlayOptions.RateUnit"));
        ui_kit::TabsOf(*unitTabs_[i]).SetTabs(unitTabs);
        alternates_[i] = Borrowed<Visual2DNode>(CreateText(
            fonts, body, i == 0 ? "PlayOptions.scrollSpeed.Other" : "PlayOptions.accelerate.Other", 12, 600, Caption));
    }
    for (std::size_t i = 0; i < boxes_.size(); ++i)
    {
        const std::wstring unit = i == Probability ? display_text::UnitOf(units.percent) : std::wstring();
        auto look = ui_form::NumberBoxLook(*theme_, BoxWidth, unit);
        boxes_[i] = Borrowed<Visual2DNode>(CreateNumberBox(body, {}, {}, 0.0, std::move(look),
                                                           std::string("PlayOptions.") + BoxKeys[i] + ".Box"));
        boxLines_[i] = Borrowed<Visual2DNode>(
            ui_form::AddFieldLine(body, {}, boxes_[i]->ZIndex(), std::string("PlayOptions.") + BoxKeys[i] + ".Line"));
    }
    seedLabel_ = Borrowed<Visual2DNode>(CreateText(fonts, body, "PlayOptions.seed.Label", 12, 600, Caption));
    seed_ = Borrowed<Visual2DNode>(CreateField(*theme_, body, "PlayOptions.seed.Field", true));

    // Named by ApplyTexts.
    std::vector<std::wstring> gauges(GaugeChoices(draft_.hpGauge).size());
    gauge_ = Borrowed<Visual2DNode>(ui_kit::Dropdown(theme_->FormDropdown(), body, {}, std::move(gauges),
                                                     "PlayOptions.HpGauge"));
    gauge_->SetZIndex(20);
    gauge_->GetComponent<SpriteVisualComponent>()->SetStyle({ui_form::FieldColor, ui_form::FieldHoverColor,
                                                              ui_form::FieldPressedColor, ui_form::FieldColor});
    // The mode option cards are made by Open for the mode it is given (ShowModeOptions).
    Dismiss();
    RefreshTexts();
}

void PlayOptionsPanel::CreateExport()
{
    exportArea_ = Borrowed<Visual2DNode>(modal_.Body().CreateChild("PlayOptions.ExportArea"));
    // The Auto card's switch row spans the card. The area above it keeps every press of its own from that row, also one
    // on the disabled button or beside the progress.
    exportArea_->SetZIndex(1);
    exportArea_->AddComponent<RectangleCollider2DComponent>();
    exportArea_->AddComponent<PointerReceiverComponent>();
    ButtonStyle look = theme_->SecondaryButton();
    look.text.size = ExportTextSize;
    look.padding = ExportPadding;
    look.frame.states = ExportFill;
    export_ = Borrowed<Visual2DNode>(ui_kit::Button(look, *exportArea_, {}, L"", "PlayOptions.ExportAuto"));
    icons_.push_back(LeaseIcon(visuals_.Get(), *skin_, L"Icons.x"));
    exportView_.Create(*exportArea_, theme_->Fonts(), ExportLayout, icons_.back().Get(), "PlayOptions.ExportProgress");
}

void PlayOptionsPanel::ShowExport(const std::optional<double> progress)
{
    if (std::exchange(exportProgress_, progress) != progress)
        ++revision_;
    export_->SetVisible(!progress);
    exportView_.Show(progress, *texts_);
}

std::optional<ChosenPlayOptions> PlayOptionsPanel::TakeExport()
{
    return std::exchange(exported_, std::nullopt);
}

PlayOptionsPanel::CardNodes PlayOptionsPanel::CreateCard(const std::string &name, const wchar_t *icon,
                                                         std::vector<ImageLease> &leases)
{
    auto &body = modal_.Body();
    CardNodes card;
    card.fill = Borrowed<Visual2DNode>(CreateRule(body, name + ".Card"));
    card.fill->GetComponent<SpriteVisualComponent>()->SetStyle(
        {ui_colors::Faded(ui_colors::White, .72F), ui_colors::Faded(ui_colors::White, .72F), ui_colors::Faded(ui_colors::White, .72F),
         ui_colors::Faded(ui_colors::White, .72F)});
    // The frame: four lines in the light rule colour around the fill.
    for (std::size_t i = 0; i < card.edges.size(); ++i)
    {
        card.edges[i] = Borrowed<Visual2DNode>(CreateRule(body, name + ".Edge." + std::to_string(i)));
        constexpr auto edge = ui_colors::Rgb(0xC7DAF4, .7F);
        card.edges[i]->GetComponent<SpriteVisualComponent>()->SetStyle({edge, edge, edge, edge});
    }
    leases.push_back(LeaseIcon(visuals_.Get(), *skin_, icon));
    card.icon = Borrowed<Visual2DNode>(CreateIcon(body, name + ".Icon", leases.back().Get(), BrandText));
    card.name = Borrowed<Visual2DNode>(CreateText(theme_->Fonts(), body, name + ".Name", 14, 600, Ink));
    return card;
}

bool PlayOptionsPanel::SwitchOn(const Flag flag)
{
    const bool pitch = flag == MusicPitch || flag == HitPitch;
    return SwitchReachable(flag) && FlagValue(flag) != pitch;
}

bool &PlayOptionsPanel::FlagValue(const Flag flag)
{
    // Where each Flag is kept, in the enum's order.
    using Keeper = bool &(*)(PlayOptionsPanel &);
    static constexpr std::array<Keeper, FlagCount> keepers{
        [](PlayOptionsPanel &panel) -> bool & { return panel.draft_.mirror; },
        [](PlayOptionsPanel &panel) -> bool & { return panel.draft_.random.enabled; },
        [](PlayOptionsPanel &panel) -> bool & { return panel.draft_.ignoreScrollEffects; },
        [](PlayOptionsPanel &panel) -> bool & { return panel.draft_.metronome; },
        [](PlayOptionsPanel &panel) -> bool & { return panel.draft_.preserveMusicPitch; },
        [](PlayOptionsPanel &panel) -> bool & { return panel.draft_.preserveHitSoundPitch; },
        [](PlayOptionsPanel &panel) -> bool & { return panel.overrideJudge_; },
        [](PlayOptionsPanel &panel) -> bool & { return panel.draft_.autoPlay; },
    };
    return keepers[flag](*this);
}

PlayOptions::ScrollUnit &PlayOptionsPanel::UnitOf(const Box box)
{
    return box == Speed ? draft_.scrollUnit : draft_.accelerateUnit;
}

double &PlayOptionsPanel::ValueOf(const Box box)
{
    return box == Speed ? draft_.scrollSpeed : draft_.accelerate;
}

void PlayOptionsPanel::ShowModeOptions(std::vector<ModeOptionDefinition> modeOptions)
{
    const bool same = std::ranges::equal(modeOptions, modeOptionCards_, {}, {}, &ModeOptionCard::definition);
    if (same)
        return;
    RemoveModeOptionCards();
    auto &body = modal_.Body();
    for (auto &definition : modeOptions)
    {
        ModeOptionCard card;
        const auto name = "PlayOptions." + ModeOptionNodeName(definition.key); // PlayOptions.MaxStrokes
        card.card = CreateCard(name, ModeOptionIcon, modeOptionIcons_);
        std::vector<Tab> values;
        for (int value = definition.minimum; value <= definition.maximum; ++value)
            values.push_back({std::to_wstring(value), 0});
        card.tabs = Borrowed<Visual2DNode>(
            ui_kit::Tabs(ui_form::SegmentedTabsLook(*theme_), body, ModeTabGap, name + ".Tabs"));
        ui_kit::TabsOf(*card.tabs).SetTabs(std::move(values));
        card.definition = std::move(definition);
        modeOptionCards_.push_back(std::move(card));
    }
}

void PlayOptionsPanel::RemoveModeOptionCards() noexcept
{
    // The cards end their borrows before their nodes go.
    std::vector<NodeId> ids;
    for (const auto &option : modeOptionCards_)
    {
        const auto &card = option.card;
        ids.insert(ids.end(), {card.fill->Id(), card.icon->Id(), card.name->Id(), option.tabs->Id()});
        for (const auto &edge : card.edges)
            ids.push_back(edge->Id());
    }
    modeOptionCards_.clear();
    auto &body = modal_.Body();
    for (const NodeId id : ids)
        static_cast<void>(body.RemoveChild(id));
    // Their icons' images go once no node draws them.
    modeOptionIcons_.clear();
}

void PlayOptionsPanel::Open(const ChosenPlayOptions &options, PlayOptionsSubject subject)
{
    ShowModeOptions(std::move(subject.modeOptions));
    subject_ = std::move(subject);
    subject_.baseBpm = UsableBase(subject_.baseBpm);
    draft_ = options;
    overrideJudge_ = options.judgeLevel.has_value();
    touched_ = {};
    applied_.reset();
    exported_.reset();
    exportCancelled_ = false;
    invalidSeed_ = false;
    pane_ = Pane::General;
    modal_.SetVisible(true);
    RefreshValues();
    RefreshTexts();
    Layout();
}

void PlayOptionsPanel::Reset()
{
    draft_ = {};
    overrideJudge_ = false;
    touched_ = {};
    invalidSeed_ = false;
    ui_kit::DropdownOf(*gauge_).Close();
    RefreshValues();
    RefreshTexts();
    Layout();
}

void PlayOptionsPanel::ShowPane(const Pane pane)
{
    pane_ = pane;
    ui_kit::DropdownOf(*gauge_).Close();
    Layout();
}

void PlayOptionsPanel::ShowBoxRanges()
{
    const auto rangeOf = [this](const Box box) {
        if (box == Judge)
            return JudgeLevels;
        if (box == Probability)
            return Percent;
        if (UnitOf(box) == PlayOptions::ScrollUnit::Bpm)
            return Bpm;
        return box == Speed ? SpeedMultiplier : AccelerateMultiplier;
    };
    for (std::size_t i = 0; i < boxes_.size(); ++i)
        BoxOf(*boxes_[i]).SetRange(rangeOf(static_cast<Box>(i)));
}

void PlayOptionsPanel::RefreshValues()
{
    ShowBoxRanges();
    const std::array values{draft_.scrollSpeed, draft_.accelerate, draft_.judgeLevel.value_or(JudgeLevel{}).Value(),
                            draft_.random.attemptProbability * 100};
    for (std::size_t i = 0; i < boxes_.size(); ++i)
        BoxOf(*boxes_[i]).SetValue(values[i]);
    SetFieldText(*seed_, draft_.randomSeed ? std::to_wstring(*draft_.randomSeed) : std::wstring{});
    ui_kit::DropdownOf(*gauge_).SetSelectedIndex(GaugeIndex(draft_.hpGauge));
    for (std::size_t i = 0; i < flags_.size(); ++i)
    {
        const auto flag = static_cast<Flag>(i);
        flags_[i].row->SetEnabled(SwitchReachable(flag));
        ui_kit::ShowSwitch(*flags_[i].toggle, SwitchOn(flag), SwitchReachable(flag));
    }
    export_->SetEnabled(subject_.canExportAuto);
    RefreshAlternates();
}

std::optional<double> PlayOptionsPanel::ChangedValue(const Box box) const
{
    const bool changed = touched_[box] || BoxOf(*boxes_[box]).IsEditing();
    return changed ? std::optional<double>(BoxValue(box)) : std::nullopt;
}

double PlayOptionsPanel::BoxValue(const Box box) const
{
    const auto &component = BoxOf(*boxes_[box]);
    if (!component.IsEditing())
        return component.Value();
    // Typed text counts as Enter would take it: a number within the range, or the value again.
    const auto typed = ParseNumber(component.Text());
    return typed ? Within(component.Range(), *typed) : component.Value();
}

void PlayOptionsPanel::RefreshAlternates()
{
    // The speed and Accelerate in the other unit; nothing to show without a chart's base BPM.
    const std::array units{draft_.scrollUnit, draft_.accelerateUnit};
    for (std::size_t i = 0; i < alternates_.size(); ++i)
    {
        const auto box = static_cast<Box>(i);
        std::wstring text;
        if (subject_.baseBpm)
        {
            const double value = BoxValue(box);
            const double base = *subject_.baseBpm;
            const double multiplier = units[i] == PlayOptions::ScrollUnit::Bpm ? value / base : value;
            const double shown = box == Rate ? std::clamp(multiplier, PlayOptions::MinimumAccelerate,
                                                          PlayOptions::MaximumAccelerate)
                                             : multiplier;
            const PlayOptionUnits written = PlayOptionUnitsOf(*texts_);
            text = units[i] == PlayOptions::ScrollUnit::Bpm ? FormatMultiplier(shown, written)
                                                             : FormatBpm(value * base, written);
        }
        SetText(theme_->Fonts(), *alternates_[i], text);
    }
}

void PlayOptionsPanel::ChangeUnit(const Box box, const PlayOptions::ScrollUnit unit)
{
    auto &current = UnitOf(box);
    // Without a chart's base BPM there is nothing to convert through: the unit and its number stay.
    if (current == unit || !subject_.baseBpm)
        return;
    const double value = BoxValue(box);
    current = unit;
    ShowBoxRanges();
    // Through the chart's base BPM, so the speed stays the same (130 BPM at x1.20 is 156).
    const double base = *subject_.baseBpm;
    const double converted = unit == PlayOptions::ScrollUnit::Bpm ? value * base : value / base;
    auto &component = BoxOf(*boxes_[box]);
    component.SetValue(converted);
    ValueOf(box) = component.Value();
    touched_[box] = true;
    RefreshAlternates();
}

std::optional<NodeId> PlayOptionsPanel::TakeFocusRequest()
{
    return std::exchange(focusRequest_, std::nullopt);
}

void PlayOptionsPanel::Close()
{
    if (!IsVisible())
        return;
    if (auto edited = Edited())
    {
        applied_ = std::move(edited);
        Dismiss();
    }
}

std::optional<ChosenPlayOptions> PlayOptionsPanel::Edited()
{
    ui_kit::DropdownOf(*gauge_).Close();
    // A box the player moved, stepped or typed in gives its value; the others keep the value they were opened with,
    // even one outside the box's range or with more places than it shows.
    auto candidate = draft_;
    candidate.scrollSpeed = ChangedValue(Speed).value_or(draft_.scrollSpeed);
    candidate.accelerate = ChangedValue(Rate).value_or(draft_.accelerate);
    if (const auto percent = ChangedValue(Probability))
        candidate.random.attemptProbability = *percent / 100;
    candidate.judgeLevel = std::nullopt;
    if (overrideJudge_)
    {
        const double opened = draft_.judgeLevel ? draft_.judgeLevel->Value() : BoxValue(Judge);
        // The box keeps its number on the level grid, so a level always comes out.
        candidate.judgeLevel = JudgeLevel::From(ChangedValue(Judge).value_or(opened));
    }
    // The boxes keep their numbers within range; only the seed is typed freely. An empty field leaves it open.
    const std::wstring_view seedText = FieldInput(*seed_).Text();
    candidate.randomSeed = SeedOf(seedText);
    if (!candidate.randomSeed && !seedText.empty())
    {
        invalidSeed_ = true;
        pane_ = Pane::Mode;
        RefreshTexts();
        Layout();
        for (const auto &child : seed_->Children())
            if (child->GetComponent<TextFieldComponent>() != nullptr)
                focusRequest_ = child->Id();
        return std::nullopt;
    }
    return candidate;
}

void PlayOptionsPanel::Dismiss() noexcept
{
    // Hiding the modal hides its boxes and fields; the Scene's keyboard router then drops a focus.
    ui_kit::DropdownOf(*gauge_).Close();
    modal_.SetVisible(false);
    ++revision_;
}

void PlayOptionsPanel::RefreshTexts()
{
    ++revision_;
    const auto get = [this](std::string_view key) { return texts_->Get(std::string("PlayOptions.") + std::string(key)); };
    const auto &fonts = theme_->Fonts();
    modal_.SetTexts(get("title"), get("reset"), {}, get("done"));
    SetText(fonts, *navLabels_[0], get("general"));
    const std::wstring_view modeName = texts_->Get(ModeNameTextKey(subject_.mode));
    const std::wstring modeId = Wide(subject_.mode);
    SetText(fonts, *navLabels_[1], modeName.empty() ? std::wstring_view(modeId) : modeName);
    for (std::size_t i = 0; i < cards_.size(); ++i)
        SetText(fonts, *cards_[i].name, CardFlags[i] ? std::wstring_view() : get(CardKeys[i]));
    for (std::size_t i = 0; i < flags_.size(); ++i)
        SetText(fonts, *flags_[i].label, get(FlagTexts[i]));
    for (const auto &option : modeOptionCards_)
        SetText(fonts, *option.card.name, get(option.definition.textKey));
    SetText(fonts, *pitchLabel_, get("pitch"));
    SetText(fonts, *export_, get("exportAuto"));
    exportView_.Show(exportProgress_, *texts_);
    // The BPM / x tabs name the units every value is written in.
    const PlayOptionUnits units = PlayOptionUnitsOf(*texts_);
    const std::wstring bpm = display_text::UnitOf(units.bpm), multiplier = display_text::UnitOf(units.multiplier);
    for (const auto &unitTab : unitTabs_)
    {
        auto &group = ui_kit::TabsOf(*unitTab);
        auto tabs = group.Tabs();
        if (tabs.size() == 2 && (tabs[BpmTab].label != bpm || tabs[MultiplierTab].label != multiplier))
        {
            tabs[BpmTab].label = bpm;
            tabs[MultiplierTab].label = multiplier;
            group.SetTabs(std::move(tabs));
        }
    }
    SetText(fonts, *seedLabel_, get("seed"));
    // Each gauge by its name.
    std::vector<std::wstring> gauges;
    for (const HpGaugeKind kind : GaugeChoices(draft_.hpGauge))
        gauges.emplace_back(texts_->Get(std::string("HpGauge.") + std::string(FindHpGauge(kind)->name)));
    auto &dropdown = ui_kit::DropdownOf(*gauge_);
    if (dropdown.Items() != gauges)
        dropdown.SetItems(std::move(gauges));
    dropdown.SetSelectedIndex(GaugeIndex(draft_.hpGauge));
    if (invalidSeed_)
    {
        modal_.SetStatus(texts_->Format("PlayOptions.invalidValue", get("seed"), get("invalidSeed")));
    }
    else
        modal_.SetStatus({});
}

bool PlayOptionsPanel::ProcessAction(const Action &action)
{
    if (!IsVisible() || !modal_.Owns(action.source))
        return false;
    // A click into the seed closes the gauge list; Enter or Escape in it closes the panel like Done.
    const std::array<const Borrowed<Visual2DNode>, 1> fields{seed_};
    if (const auto request = FieldRequestOf(fields, action))
    {
        if (action.FocusGained().value_or(false))
            ui_kit::DropdownOf(*gauge_).Close();
        if (*request != FieldRequest::None)
            Close();
        return true;
    }
    if (const auto selected = action.SelectedIndex(); selected && action.source == gauge_->Id())
    {
        const auto choices = GaugeChoices(draft_.hpGauge);
        if (*selected < choices.size())
            draft_.hpGauge = choices[*selected];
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
    if (action.source == export_->Id())
    {
        exported_ = Edited();
        return true;
    }
    if (exportView_.IsCancel(action.source))
    {
        exportCancelled_ = true;
        return true;
    }
    for (std::size_t i = 0; i < navTabs_.size(); ++i)
        if (action.source == navTabs_[i]->Id())
        {
            ShowPane(i == 0 ? Pane::General : Pane::Mode);
            return true;
        }
    for (std::size_t i = 0; i < flags_.size(); ++i)
        if (action.source == flags_[i].row->Id())
        {
            ToggleFlag(i);
            return true;
        }
    return false;
}

void PlayOptionsPanel::ToggleFlag(const std::size_t index)
{
    const auto flag = static_cast<Flag>(index);
    FlagValue(flag) = !FlagValue(flag);
    ui_kit::ShowSwitch(*flags_[flag].toggle, SwitchOn(flag), SwitchReachable(flag));
    Layout();
}

bool PlayOptionsPanel::ProcessChoice(const Action &action)
{
    const std::optional<std::size_t> tab = action.SelectedIndex();
    for (std::size_t i = 0; i < unitTabs_.size(); ++i)
        if (tab && action.source == unitTabs_[i]->Id())
        {
            const auto unit = *tab == BpmTab ? PlayOptions::ScrollUnit::Bpm : PlayOptions::ScrollUnit::Multiplier;
            ChangeUnit(i == 0 ? Speed : Rate, unit);
            Layout();
            return true;
        }
    for (const auto &option : modeOptionCards_)
        if (tab && action.source == option.tabs->Id())
        {
            draft_.modeOptions.Set(option.definition.key, option.definition.minimum + static_cast<int>(*tab));
            Layout();
            return true;
        }
    // A number box moved or took its value: the speed and Accelerate keep the draft and the other unit in step.
    for (std::size_t i = 0; i < boxes_.size(); ++i)
        if (action.Value() && action.source == boxes_[i]->Id())
        {
            touched_[i] = true;
            if (i == Speed || i == Rate)
                ValueOf(static_cast<Box>(i)) = *action.Value();
            RefreshAlternates();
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
    StyleField(*seed_, SeedReachable());
    // F2 restores the defaults like Reset, and F1 closes the panel it opened (osu!'s mod select keys).
    if (ScreenKeyPressed(input, keys, VK_F2))
        Reset();
    // Enter is Done's click. The panel has no cancel, so Escape and F1 (osu!'s mod select key) close it like Done;
    // a box or the seed being typed in takes Escape and Enter first.
    if (const auto click = modal_.KeyClick(input, keys))
        static_cast<void>(ProcessAction(*click));
    else if (ScreenKeyPressed(input, keys, VK_F1) || ScreenKeyPressed(input, keys, VK_ESCAPE))
        Close();
}

std::optional<ChosenPlayOptions> PlayOptionsPanel::TakeApplied()
{
    return std::exchange(applied_, std::nullopt);
}

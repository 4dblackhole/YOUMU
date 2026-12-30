#include "DifficultyPanel.h"
#include "App/DifficultyDisplay.h"
#include "Presentation/DisplayText.h"
#include "Presentation/UiFormLooks.h"
#include "Presentation/UiKit.h"
#include "SongSelectLayout.h"
#include <algorithm>
#include <span>
#include <string_view>
#include <utility>

using namespace PhantomCore;
using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;
    constexpr float Width = 1000;
    // As many rows as the longest list (keyboard, two strokes) has: a way of playing keeps its place on the screen.
    constexpr std::size_t RowsInView = 19;
    constexpr float BodyHeight = DifficultyStyleList::HeightFor(RowsInView);
    // The choices stand beside the title, above the body.
    constexpr float ChoiceTop = -54, ChoiceHeight = 28;
    constexpr float ListWidth = 420, RightLeft = 440;
    constexpr Rect Tools{RightLeft, ChoiceTop, 160, ChoiceHeight}, Strokes{604, ChoiceTop, 176, ChoiceHeight};
    constexpr Rect BuzzLabel{806, ChoiceTop, 90, ChoiceHeight}, Buzz{908, ChoiceTop + 3, 44, 22};
    // A choice's room beside its name, and an underlined tab's; the names are in the size of UiTheme::FormTabs.
    constexpr float ChoiceGap = 4, ChoicePadding = 11, TabPadding = 3, TabTextSize = 13;
    constexpr float GoalGap = 6, GoalHeight = 60, GoalInset = 9, GoalLine = 3;
    constexpr float GoalNameTop = 8, GoalNameHeight = 16, GoalNameSize = 12, GoalValueTop = 25, GoalValueHeight = 26,
                    GoalValueSize = 21;
    constexpr Rect Tabs{RightLeft, 72, 240, 26};
    constexpr float TabGap = 20, ContentTop = 108;
    // The tabs' text keys, in the order of DifficultyTool and DifficultyPanel::Tab.
    constexpr auto ToolKeys = [] {
        std::array<std::string_view, DifficultyToolCount> keys{};
        std::ranges::transform(DifficultyToolChoices, keys.begin(), &DifficultyChoice<DifficultyTool>::textKey);
        return keys;
    }();
    constexpr std::array<std::string_view, 2> TabKeys{"Difficulty.graph", "Difficulty.parameters"};
    constexpr auto GoalFill = ui_colors::Rgb(0xFFFFFF, .74F), GoalHover = ui_colors::Rgb(0xFFFFFF);

    [[nodiscard]] Tab TabNamed(std::wstring name, const float padding)
    {
        const float width = EstimateCaptionWidth(name, TabTextSize) + 2 * padding;
        return {std::move(name), width};
    }
    [[nodiscard]] std::vector<Tab> TabsFor(const TextCatalog &texts, const std::span<const std::string_view> keys,
                                           const float padding)
    {
        std::vector<Tab> tabs;
        for (const auto key : keys)
            tabs.push_back(TabNamed(std::wstring(texts.Get(key)), padding));
        return tabs;
    }
    // The way of playing of the rows with the lowest total, the first of equal ones: the one the song list's number is of
    // (GradesFor).
    [[nodiscard]] std::size_t EasiestOf(const std::span<const DifficultyStyleList::Row> rows,
                                        const std::vector<StyleGrades> &grades, const std::size_t goal)
    {
        return std::ranges::min_element(rows, {}, [&](const DifficultyStyleList::Row &row) {
                   return grades[row.style][goal].total;
               })->style;
    }
} // namespace

DifficultyPanel::DifficultyPanel(Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                                 const UiTheme &theme, ScreenVisual2DManager *visuals)
    : theme_(theme), texts_(texts), canvas_(canvas),
      modal_(canvas, skin, theme, {"Difficulty", Width, false, false, Borrowed<ScreenVisual2DManager>(visuals), false}),
      tools_(ui_kit::Tabs(ui_form::SegmentedTabsLook(theme), modal_.Body(), ChoiceGap, "Difficulty.Tool")),
      strokes_(ui_kit::Tabs(ui_form::SegmentedTabsLook(theme), modal_.Body(), ChoiceGap, "Difficulty.Strokes")),
      buzzLabel_(CreateCaption(theme.Fonts(), modal_.Body(), {}, L"", 13, 700, theme::Ink, "Difficulty.MonoBuzzLabel")),
      buzz_(ui_kit::Switch(theme, modal_.Body(), {}, "Difficulty.MonoBuzz")),
      tabs_(ui_kit::Tabs(theme.FormTabs(), modal_.Body(), TabGap, "Difficulty.Tabs")), styles_(theme, modal_.Body()),
      graph_(theme, canvas, modal_.Body(), visuals), parameters_(theme, modal_.Body())
{
    CreateGoals();
    Dismiss();
    RefreshTexts();
}

void DifficultyPanel::CreateGoals()
{
    const auto &fonts = theme_->Fonts();
    for (std::size_t i = 0; i < goals_.size(); ++i)
    {
        auto &goal = goals_[i];
        goal.box = CreateButton(modal_.Body(), {}, L"", "Difficulty.Goal." + std::string(DifficultyGoalChoices[i].name));
        VisualStyle style{};
        style.normal = style.disabled = GoalFill;
        style.hovered = style.pressed = GoalHover;
        RequireComponent<SpriteVisualComponent>(*goal.box).SetStyle(style);
        goal.name = CreateCaption(fonts, *goal.box, {}, L"", GoalNameSize, 600, theme::Caption, "Name");
        goal.value = CreateNumber(fonts, *goal.box, {}, L"", GoalValueSize, 800, theme::Ink, "Value");
        goal.line = CreatePanel(*goal.box, {}, "Line");
    }
}

void DifficultyPanel::Open(const DifficultyView &view)
{
    scale_ = view.scale;
    goal_ = view.goal;
    tool_ = view.basis.tool;
    // A chosen way of playing is shown whatever the play options' strokes: its own strokes open with it.
    const auto styles = DifficultyRules::Styles();
    const bool chosen = view.basis.style && *view.basis.style < styles.size();
    strokeChoice_ = chosen ? std::max(view.strokes, styles[*view.basis.style].strokes) : view.strokes;
    monoBuzz_ = true;
    tab_ = Tab::Graph;
    // Without one the easiest takes its place when the table comes (Refresh).
    style_ = chosen ? view.basis.style : std::nullopt;
    styles_.ScrollToTop();
    Changed();
    modal_.SetVisible(true);
    Layout();
}

void DifficultyPanel::Dismiss() noexcept
{
    modal_.SetVisible(false);
    graph_.Clear();
}

void DifficultyPanel::RefreshTexts()
{
    const auto &texts = *texts_;
    modal_.SetTexts(texts.Get("Difficulty.title"), L"", L"", texts.Get("Difficulty.done"));
    ui_kit::TabsOf(*tools_).SetTabs(TabsFor(texts, ToolKeys, ChoicePadding));
    std::vector<::PhantomCore::Tab> strokes;
    for (std::size_t count = 1; count <= DifficultyStrokesCount; ++count)
        strokes.push_back(TabNamed(texts.Format("Difficulty.strokeFormat", count), ChoicePadding));
    ui_kit::TabsOf(*strokes_).SetTabs(std::move(strokes));
    ui_kit::TabsOf(*tabs_).SetTabs(TabsFor(texts, TabKeys, TabPadding));
    SetCaption(theme_->Fonts(), *buzzLabel_, std::wstring(texts.Get("Difficulty.monoBuzz")));
    for (std::size_t i = 0; i < goals_.size(); ++i)
        SetCaption(theme_->Fonts(), *goals_[i].name, std::wstring(texts.Get(DifficultyGoalChoices[i].textKey)));
    styles_.RefreshTexts(texts);
    graph_.RefreshTexts(texts);
    Changed();
    Layout();
}

void DifficultyPanel::Layout()
{
    modal_.Layout(BodyHeight);
    const auto place = [](Visual2DNode &node, const Rect bounds) { node.SetBounds(TopLeft(bounds, BodyHeight)); };
    place(*tools_, Tools);
    place(*strokes_, Strokes);
    place(*buzzLabel_, BuzzLabel);
    place(*buzz_, Buzz);
    place(*tabs_, Tabs);
    const float right = modal_.BodyWidth() - RightLeft;
    const auto count = static_cast<float>(goals_.size());
    const float goalWidth = (right - GoalGap * (count - 1)) / count;
    for (std::size_t i = 0; i < goals_.size(); ++i)
    {
        const auto &goal = goals_[i];
        place(*goal.box, {RightLeft + static_cast<float>(i) * (goalWidth + GoalGap), 0, goalWidth, GoalHeight});
        goal.name->SetBounds(TopLeft({GoalInset, GoalNameTop, goalWidth - GoalInset, GoalNameHeight}, GoalHeight));
        goal.value->SetBounds(TopLeft({GoalInset, GoalValueTop, goalWidth - GoalInset, GoalValueHeight}, GoalHeight));
        goal.line->SetBounds({0, 0, goalWidth, GoalLine});
    }
    styles_.Layout({0, 0, ListWidth, BodyHeight});
    const Rect content{RightLeft, ContentTop, right, BodyHeight - ContentTop};
    const float pixels = canvas_->PixelScale() * modal_.Scale();
    graph_.Layout(content, pixels > 0 ? 1 / pixels : 1);
    parameters_.Layout(content);
    Changed();
}

std::vector<DifficultyStyleList::Row> DifficultyPanel::RowsOf(const std::vector<StyleGrades> *const grades,
                                                              const DifficultyRules &rules) const
{
    std::vector<DifficultyStyleList::Row> rows;
    const auto styles = DifficultyRules::Styles();
    for (std::size_t index = 0; index < styles.size(); ++index)
    {
        const auto &style = styles[index];
        if (!Plays(style, tool_, strokeChoice_))
            continue;
        auto &row = rows.emplace_back(index, DifficultyStyleName(*texts_, style.name));
        if (grades == nullptr)
            continue;
        const auto &grade = (*grades)[index][GoalIndex()];
        row.values = {rules.Shown(grade.physical, scale_), rules.Shown(grade.reading, scale_), rules.Shown(grade.total, scale_)};
    }
    return rows;
}

void DifficultyPanel::Follow(DifficultyDetails &details)
{
    if (seen_ == details.Revision())
        return;
    Refresh(details);
    seen_ = details.Revision();
}

void DifficultyPanel::Refresh(DifficultyDetails &details)
{
    const auto &rules = details.Rules();
    const auto *const table = details.Table();
    const auto *const grades = table != nullptr ? &table->For(monoBuzz_) : nullptr;
    const auto rows = RowsOf(grades, rules);
    // A way of playing the choices no longer hold gives its place to the easiest one.
    const bool kept = style_ && std::ranges::find(rows, *style_, &DifficultyStyleList::Row::style) != rows.end();
    if (grades != nullptr && !kept)
        style_ = EasiestOf(rows, *grades, GoalIndex());
    styles_.Show(rows, style_);

    const auto *const chosen = grades != nullptr ? &(*grades)[*style_] : nullptr;
    ShowGoals(chosen, rules);
    details.Choose(chosen != nullptr ? std::optional<DifficultyGraphChoice>({*style_, (*chosen)[GoalIndex()].way}) : std::nullopt);
    if (tab_ == Tab::Graph)
        graph_.Show(chosen != nullptr ? DifficultyStyleName(*texts_, DifficultyRules::Styles()[*style_].name) : std::wstring{},
                    details.Graph(), rules, scale_);
    else
        parameters_.Show(rules.Parameters());
    graph_.SetVisible(tab_ == Tab::Graph);
    parameters_.SetVisible(tab_ == Tab::Parameters);
    ui_kit::TabsOf(*tools_).SetChosen(static_cast<std::size_t>(tool_));
    ui_kit::TabsOf(*strokes_).SetChosen(static_cast<std::size_t>(strokeChoice_));
    ui_kit::TabsOf(*tabs_).SetChosen(static_cast<std::size_t>(tab_));
    ui_kit::ShowSwitch(*buzz_, monoBuzz_, true);
    ++revision_;
}

std::uint64_t DifficultyPanel::Revision() const
{
    return revision_ + styles_.ScrollRevision() + parameters_.ScrollRevision();
}

void DifficultyPanel::ShowGoals(const StyleGrades *const grades, const DifficultyRules &rules)
{
    for (std::size_t i = 0; i < goals_.size(); ++i)
    {
        const auto shown = grades != nullptr ? rules.Shown((*grades)[i].total, scale_) : std::nullopt;
        RequireComponent<TextVisualComponent>(*goals_[i].value).SetText(display_text::Difficulty(shown));
        ApplyFlatStyle(*goals_[i].line, i == GoalIndex() ? theme::Brand : ui_form::FieldLineColor);
    }
}

bool DifficultyPanel::ProcessChoice(const Action &action)
{
    if (action.source == buzz_->Id())
    {
        monoBuzz_ = !monoBuzz_;
        return true;
    }
    const auto selected = action.SelectedIndex();
    if (!selected)
        return false;
    if (action.source == tools_->Id())
        tool_ = static_cast<DifficultyTool>(*selected);
    else if (action.source == strokes_->Id())
        strokeChoice_ = static_cast<DifficultyStrokes>(*selected);
    else if (action.source == tabs_->Id())
        tab_ = static_cast<Tab>(*selected);
    else
        return false;
    return true;
}

void DifficultyPanel::ProcessAction(const Action &action)
{
    if (!IsVisible() || !modal_.Owns(action.source))
        return;
    if (ProcessChoice(action))
    {
        Changed();
        return;
    }
    if (action.Type() != ActionType::Clicked)
        return;
    if (modal_.IsPrimary(action.source))
    {
        Dismiss();
        return;
    }
    if (const auto style = styles_.Clicked(action))
    {
        // Without a table there is nothing to choose; the easiest is chosen when it comes.
        style_ = style_ ? style : std::nullopt;
        Changed();
        return;
    }
    const auto goal = std::ranges::find(goals_, action.source, [](const GoalBox &box) { return box.box->Id(); });
    if (goal == goals_.end())
        return;
    goal_ = DifficultyGoalChoices[static_cast<std::size_t>(goal - goals_.begin())].value;
    Changed();
}

void DifficultyPanel::ProcessInput(const InputState &input, const KeyboardResult &keys)
{
    if (!IsVisible())
        return;
    // Enter is Done's click; there is no cancel, so Escape closes the panel like it.
    if (const auto click = modal_.KeyClick(input, keys))
        ProcessAction(*click);
    else if (ui_modal::ScreenKeyPressed(input, keys, VK_ESCAPE))
        Dismiss();
}

#include "App/AssetPaths.h"
#include "../EditorTime.h"
#include "../EditorTimeAxis.h"
#include "EditorComposeTab.h"
#include "Presentation/UiKit.h"
#include <algorithm>
#include <format>
#include <span>
#include <sstream>
#include <utility>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;
using layout::Channel;

namespace
{
    // The view tabs' captions in ComposeView order, each as wide as its text.
    constexpr std::array<std::string_view, ComposeViewCount> ViewKeys{"Editor.realtime", "Editor.overview",
                                                                       "Editor.preview"};
    constexpr float ViewTabRoom = 2, ViewTabHeight = 40;
    // The Beat row after the tool strip: caption, the slider, the division, then 1/ and the field for 1/17..1/1024.
    constexpr float BeatCaptionWidth = 30, BeatCaptionRoom = 38, CaptionHeight = 20, SliderRoom = 10, ThumbRoom = 3;
    constexpr float SliderHeight = 18, DivisionWidth = 44, DivisionHeight = 24, DivisionRoom = 50, PrefixWidth = 16;
    constexpr float FieldWidth = 84, FieldHeight = 32;
    // The cursor's position over the heads, at the ruler's height.
    constexpr float PositionInset = 10;

    // The cursor's grid position (the one a step moves from): its measure and the reduced whole-note fraction in it.
    std::wstring PositionLabel(const MusicalTimeline &timeline, const double milliseconds, const int division)
    {
        const auto position = NearestGridPosition(timeline, milliseconds, division);
        return std::format(L"{} · {}", position.measure + 1, Wide(Fraction(position.fraction)));
    }

    // Each tab as wide as its caption in the look's text size.
    [[nodiscard]] std::vector<Tab> ViewTabs(const TextCatalog &texts, const TabStyle &look)
    {
        std::vector<Tab> tabs;
        for (const auto key : ViewKeys)
        {
            std::wstring caption(texts.Get(key));
            const float width = EstimateTextWidth(caption, look.text.size) + ViewTabRoom;
            tabs.push_back({std::move(caption), width});
        }
        return tabs;
    }

    [[nodiscard]] float TabsWidth(const std::vector<Tab> &tabs) noexcept
    {
        float width = 0;
        for (const Tab &tab : tabs)
            width += tab.width;
        return width + layout::ViewTabGap * static_cast<float>(tabs.empty() ? 0 : tabs.size() - 1);
    }
} // namespace

void EditorComposeTab::Initialize(Visual2DNode &editorNode)
{
    InitializeForm(editorNode, "Compose.Form");
    headsNode_ = FormNode().CreateChild("Compose.Heads");
    heads_.emplace(view_.Theme(), *headsNode_);
    // Sized first: a form places its controls from its node's top-left.
    Resize();
    Declare();
}

void EditorComposeTab::Declare()
{
    DeclareTools();
    for (auto *channel : channels_)
        channel->DeclareHead(*heads_);
    rulerPosition_ = heads_->Label({0, layout::TrackTop, layout::HeadWidth - PositionInset, layout::RulerHeight}, L"",
                                   view_.Theme().Editor().rulerPosition, TextAlignment::Trailing);
    for (EditorRevisionWatch *watch : {&toolsWatch_, &captionsWatch_, &lineBreakWatch_, &headsWatch_})
        watch->Forget();
}

void EditorComposeTab::DeclareTools()
{
    EditorForm &form = FormOf();
    const auto &looks = view_.Theme().Editor();
    auto tabs = ViewTabs(*texts_, looks.viewTabs);
    const Rect tabsRow{layout::ViewTabsLeft, layout::BodyTop, TabsWidth(tabs), ViewTabHeight};
    tools_.views = form.Tabs(tabsRow, std::move(tabs), looks.viewTabs, layout::ViewTabGap,
                             [](const EditorActionContext &context, const std::size_t index) {
                                 const auto view = static_cast<ComposeView>(index);
                                 if (view == ComposeView::Preview)
                                     context.state.SetPreview();
                                 else
                                     context.state.SetRealtime(view == ComposeView::Realtime);
                             });
    const float middle = layout::BodyTop + layout::ToolRowHeight * .5F;
    float x = layout::BeatLeft;
    tools_.beatCaption = form.Label({x, middle - CaptionHeight * .5F, BeatCaptionWidth, CaptionHeight}, L"",
                                    looks.beatCaption);
    x += BeatCaptionRoom + layout::BeatSliderWidth + SliderRoom;
    tools_.division = form.Label({x, middle - DivisionHeight * .5F, DivisionWidth, DivisionHeight}, L"", looks.beatValue);
    x += DivisionRoom;
    tools_.prefix = form.Label({x, middle - CaptionHeight * .5F, PrefixWidth, CaptionHeight}, L"1/", looks.beatPrefix);
    tools_.customDivision = form.Field({x + PrefixWidth, middle - FieldHeight * .5F, FieldWidth, FieldHeight}, L"", true,
                                       [](const EditorActionContext &context, const std::string &typed)
                                           -> std::optional<std::string> {
                                           if (typed.empty())
                                               return std::nullopt;
                                           const auto division = ParseInteger(typed);
                                           if (const auto *rejected = std::get_if<std::string>(&division))
                                               return *rejected;
                                           if (auto refused = EditorScoreState::CheckDivision(std::get<std::int64_t>(division)))
                                               return refused;
                                           if (auto refused = context.state.SetDivision(std::get<std::int64_t>(division)))
                                               return std::move(refused->message);
                                           return std::nullopt;
                                       });
    tools_.lineBreak = form.Button({layout::LineBreakLeft, middle - FieldHeight * .5F, layout::LineBreakWidth, FieldHeight},
                                   L"", looks.toggle, [](const EditorActionContext &context) {
                                       context.state.ReportRefusal(context.state.ToggleSystemBreak());
                                   });
    // Where a variant menu opens: placed over the pressed tool button (OpenToolMenu); it shows nothing.
    tools_.menuAnchor = form.Box({}, {0, 0, 0, 0});
}

void EditorComposeTab::Shutdown() noexcept
{
    CloseToolMenu();
    heads_.reset();
    headsNode_.Reset();
    tools_ = {};
    EditorFormTab::Shutdown();
}

void EditorComposeTab::Resize()
{
    PlaceForm({0, 0, view_.FrameLayout().width, layout::Height});
    if (headsNode_ != nullptr)
    {
        const Size size = FormNode().NodeSize();
        headsNode_->SetBounds({0, 0, size.width, size.height});
    }
    CloseToolMenu();
    for (EditorRevisionWatch *watch : {&toolsWatch_, &captionsWatch_, &lineBreakWatch_, &headsWatch_})
        watch->Forget();
}

void EditorComposeTab::Show(const bool current)
{
    EditorFormTab::Show(current);
    if (!current)
        CloseToolMenu();
}

void EditorComposeTab::Build()
{
    if (Restyled())
    {
        // The menu's anchor went with the form, which closed the menu.
        toolMenu_.reset();
        heads_->Reset();
        Declare();
    }
    const auto view = state_->Score().View();
    const bool realtime = view == ComposeView::Realtime;
    if (realtime)
    {
        DrawHeads();
        DrawRuler();
        DrawChannels();
    }
    state_->Mode().DrawChart(view_, *state_, *texts_);
    if (realtime)
    {
        DrawCutsAndRange();
        // The current time crosses the ruler, lane and channels at the judgement line.
        const auto areas = Areas();
        Box({areas.judgeX - 1, layout::TrackTop, 2, layout::ChannelsBottom - layout::TrackTop}, theme::Sun);
        Box({areas.judgeX - 4, layout::TrackTop, 8, 4}, theme::Sun);
    }
    if (state_->Mode().HasPendingPlacement() && view != ComposeView::Preview)
        Label({layout::HeadWidth + 12, layout::FooterTop - 30, ContentRight() - layout::HeadWidth - 24, 24},
              std::wstring(Texts().finishLongNote), {13, theme::Brand, TextAlignment::Leading, 700});
    DrawPanel();
    DrawToolRow();

    // A menu the overlay layer closed by itself (a tier closed under it) is gone.
    if (toolMenu_.has_value() && !view_.Overlays().IsOpen(toolMenu_->overlay))
        toolMenu_.reset();
    // The controls show again only when what they show changed.
    const auto &revisions = state_->Revisions();
    const auto texts = texts_->Revision();
    const float width = view_.FrameLayout().width;
    if (toolMenuWatch_.Moved(revisions, texts, width))
        CloseToolMenu();
    headsNode_->SetVisible(realtime);
    if (captionsWatch_.Moved(revisions, texts, width))
    {
        auto tabs = ViewTabs(*texts_, view_.Theme().Editor().viewTabs);
        FormOf().Place(tools_.views, {layout::ViewTabsLeft, layout::BodyTop, TabsWidth(tabs), ViewTabHeight});
        FormOf().SetTabs(tools_.views, std::move(tabs));
    }
    if (toolsWatch_.Moved(revisions, texts, width))
        ShowTools();
    if (lineBreakWatch_.Moved(revisions, texts, width))
        ShowLineBreak();
    if (realtime && headsWatch_.Moved(revisions, texts, width))
        ShowHeads();
}

void EditorComposeTab::ShowTools()
{
    EditorForm &form = FormOf();
    const auto view = state_->Score().View();
    form.SetChosen(tools_.views, static_cast<std::size_t>(view));
    // Preview is read-only: no note tools or beat grid.
    const bool tools = view != ComposeView::Preview;
    for (const auto id : {tools_.beatCaption, tools_.division, tools_.prefix, tools_.customDivision})
        form.SetVisible(id, tools);
    form.SetVisible(tools_.lineBreak, view == ComposeView::Score);
    form.SetText(tools_.beatCaption, std::wstring(Texts().beatDivider));
    form.SetText(tools_.division, L"1/" + std::to_wstring(state_->Score().division));
    const bool custom = state_->Score().division > 16;
    form.SetText(tools_.customDivision, custom ? std::to_wstring(state_->Score().division) : L"");
}

void EditorComposeTab::ShowLineBreak()
{
    // --- starts a new score row at the cursor's measure; lit while that measure already starts one.
    const auto &looks = view_.Theme().Editor();
    FormOf().SetLook(tools_.lineBreak, state_->HasSystemBreakAtCursor() ? looks.toggleOn : looks.toggle);
    FormOf().SetText(tools_.lineBreak, L"---  " + std::wstring(texts_->Get("Editor.lineBreak")));
}

void EditorComposeTab::ShowHeads()
{
    const auto cursor = HeadPosition();
    for (auto *channel : channels_)
        channel->ShowHead(*heads_, cursor);
    heads_->SetText(rulerPosition_, PositionLabel(state_->Document().Timeline(), state_->TimeMilliseconds(),
                                                  state_->Score().division));
}

void EditorComposeTab::DrawToolRow()
{
    Box({0, layout::BodyTop, frame_.width, layout::ToolRowHeight}, theme::Surface);
    Box({0, layout::BodyTop, frame_.width, layout::ToolRowHeight}, {1, 1, 1, .5F});
    Box({0, layout::TrackTop - 1, frame_.width, 1}, theme::RuleStrong);
    // Preview is read-only: no note tools or beat grid.
    if (state_->Score().View() == ComposeView::Preview)
        return;
    state_->Mode().DrawTools(view_, *state_, *texts_);
    // The engine slider (UiTheme::Editor().division): its 6-wide thumb's middle travels over BeatSliderWidth.
    const float middle = layout::BodyTop + layout::ToolRowHeight * .5F;
    view_.PlaceDivisionSlider({layout::BeatLeft + BeatCaptionRoom - ThumbRoom, middle - SliderHeight * .5F,
                               layout::BeatSliderWidth + ThumbRoom * 2, SliderHeight});
}

MusicalPosition EditorComposeTab::HeadPosition() const
{
    const auto &timeline = state_->Document().Timeline();
    const auto whole = std::max(0.0L, timeline.WholeNotesAtTime(Microseconds(state_->TimeMilliseconds())));
    return timeline.PositionAtWholeNotes(Rational{static_cast<std::int64_t>(std::floor(whole * 1024)), 1024});
}

void EditorComposeTab::DrawHeads()
{
    // The head column's backgrounds; its buttons and values are the heads form above them.
    const float bottom = layout::FooterTop;
    Box({0, layout::TrackTop, layout::HeadWidth, bottom - layout::TrackTop}, {1, 1, 1, .62F});
    Box({layout::HeadWidth - 1, layout::TrackTop, 1, bottom - layout::TrackTop}, theme::RuleStrong);
    Box({0, layout::TrackTop, layout::HeadWidth, layout::RulerHeight}, ui_colors::Rgb(0xEAF1FA, .97F));
    Box({0, layout::LaneTop - 1, layout::HeadWidth, 1}, theme::Rule);
    const float laneTop = layout::LaneTop, laneHeight = layout::LaneHeight;
    Box({0, laneTop, layout::HeadWidth, laneHeight}, theme::Brand);
    Image({0, laneTop, layout::HeadWidth, laneHeight}, EditorSound(view_.Skin(), L"LaneHead.png"), White);
}

void EditorComposeTab::DrawRuler()
{
    const float right = ContentRight();
    const Rect ruler{layout::HeadWidth, layout::TrackTop, right - layout::HeadWidth, layout::RulerHeight};
    Box(ruler, ui_colors::Rgb(0xEAF1FA, .97F));
    Box({ruler.x, ruler.y + ruler.height - 1, ruler.width, 1}, ui_colors::Faded(ui_colors::theme::Brand, .25F));
    // Channel rows alternate light washes under the shared time axis.
    for (std::size_t i = 1; i < layout::ChannelCount; ++i)
    {
        const auto channel = static_cast<Channel>(i);
        const float top = layout::ChannelTop(channel), h = layout::ChannelHeight(channel);
        Box({ruler.x, top, ruler.width, h}, {1, 1, 1, i % 2 ? .8F : .6F});
        Box({ruler.x, top + h - 1, ruler.width, 1}, ui_colors::Faded(ui_colors::theme::Brand, .14F));
    }

    const auto &timeline = state_->Document().Timeline();
    const auto areas = Areas();
    const auto axis = EditorTimeAxis::Realtime(timeline, state_->Score().realtimeZoom, areas.judgeX,
                                               state_->TimeMilliseconds());
    const int division = state_->Score().division;
    const auto first = MeasureNearTime(timeline, axis.TimeAt(ruler.x).count() / 1000.0);
    const auto last = MeasureNearTime(timeline, axis.TimeAt(right).count() / 1000.0);
    constexpr float channelsTop = layout::ChannelTop(Channel::Music);
    for (auto m = std::max<std::int64_t>(0, first - 1); m <= std::min(last + 1, MaximumMeasureCount - 1); ++m)
    {
        const auto span = timeline.MeasureSpan(m);
        if (span.end <= span.begin)
            continue;
        const int count = static_cast<int>(
            std::min(4096.0L, std::ceil(timeline.MeasureLength(m).Value() * division * 4)));
        float lastX = -1e9F;
        for (int i = 0; i < count; ++i)
        {
            const MusicalPosition p{m, {i, division * 4}};
            if (!timeline.IsPositionActive(p))
                continue;
            const float x = axis.X(timeline.Compile(p));
            if (x < ruler.x || x > right || x - lastX < 3)
                continue;
            lastX = x;
            const bool measureStart = i == 0, beat = i % division == 0;
            const float top = measureStart ? 4.0F : beat ? 14.0F : 19.0F;
            Box({x, ruler.y + top, measureStart ? 2.0F : 1.0F, layout::RulerHeight - top - 1},
                measureStart ? theme::Brand : ui_colors::Faded(ui_colors::theme::Brand, beat ? .55F : .25F));
            if (beat)
                Box({x, channelsTop, 1, layout::ChannelsBottom - channelsTop},
                    ui_colors::Faded(ui_colors::theme::Brand, measureStart ? .28F : .09F));
            if (measureStart)
                Label({x + 5, ruler.y + 2, 60, 16}, std::to_wstring(m + 1), {13, theme::Brand, TextAlignment::Leading, 800, true});
        }
    }
    Control(ruler, [axis](const EditorActionContext &context) {
        if (const auto &pointer = context.view.LastPointer())
            context.state.ReportRefusal(context.state.Seek(axis.TimeAt(pointer->x).count() / 1000.0));
    });
}

void EditorComposeTab::DrawPanelHeader(std::wstring title)
{
    const float left = frame_.width - layout::InspectorWidth;
    const float h = layout::FooterTop - layout::TrackTop;
    Box({left, layout::TrackTop, layout::InspectorWidth, h}, ui_colors::Rgb(0xF4F8FD));
    Box({left, layout::TrackTop, 4, h}, theme::Brand);
    Box({left, layout::TrackTop + 47, layout::InspectorWidth, 1}, theme::Rule);
    Label({left + 20, layout::TrackTop, layout::InspectorWidth - 80, 48}, std::move(title),
          {16, theme::Ink, TextAlignment::Leading, 900});
    const Rect close{frame_.width - 44, layout::TrackTop + 8, 32, 32};
    Icon({close.x + 7, close.y + 7, 18, 18}, L"x", theme::InkSoft);
    Control(close, [](const EditorActionContext &context) { context.state.ClosePanel(); });
}

void EditorComposeTab::DrawPanel()
{
    if (!state_->Panel())
        return;
    auto &channel = *channels_[static_cast<std::size_t>(*state_->Panel())];
    DrawPanelHeader(std::wstring(texts_->Get(channel.CaptionKey())));
    channel.DrawPanel(PanelBody());
}

void EditorComposeTab::UpdateKeys(const InputState &input)
{
    state_->Mode().HandleToolKeys(*state_, input);
}

void EditorComposeTab::Wheel(int direction, std::optional<Point> point, bool control)
{
    // Over the open panel the wheel scrolls its list; elsewhere Ctrl changes the realtime spacing.
    const bool overPanel = point && state_->Panel() && point->x >= frame_.width - layout::InspectorWidth;
    if (overPanel)
        state_->ScrollList(direction);
    else if (control && state_->Score().View() == ComposeView::Realtime)
        NotesChannel::StepSpacing(*state_, -direction);
    else
        state_->ReportRefusal(state_->Mode().ScrollScore(*state_, direction));
}

bool EditorComposeTab::UpdatePointer(const InputState &input, Point point)
{
    if (state_->Mode().UpdateScoreSelection(*state_, point, !input.IsMouseButtonDown(MouseButton::Left)))
        return true;
    const bool pressed = input.WasMouseButtonPressed(MouseButton::Right);
    const bool released = input.WasMouseButtonReleased(MouseButton::Right);
    if (!pressed && !released)
        return false;
    // A right press on a tool button with variants lists them at its release over the same button (a menu opened at
    // the press would take the release as a press outside it and close); a press and its release may come in one
    // frame. A press the editor did not see (it closed an open menu) leaves nothing to release.
    const auto menu = state_->Mode().ToolMenuAt(point, *texts_);
    if (pressed)
        rightPressGroup_ = menu.has_value() ? std::optional<std::size_t>{menu->group} : std::nullopt;
    if (released)
    {
        const std::optional<std::size_t> group = std::exchange(rightPressGroup_, std::nullopt);
        if (menu.has_value() && group == menu->group)
        {
            OpenToolMenu(*menu);
            return true;
        }
    }
    if (menu.has_value())
        return true;
    // Elsewhere a right press erases; the refused erase was this press, and nothing else takes it.
    return pressed && state_->ReportRefusal(state_->Mode().EditScore(*state_, point, true));
}

void EditorComposeTab::Press(const InputState &input, Point point, bool doubleClick)
{
    // Alt+click picks notes one by one, like Ctrl+click in Explorer; it neither edits nor starts a range.
    if (input.IsKeyDown(VK_LMENU) || input.IsKeyDown(VK_RMENU))
    {
        state_->Mode().ToggleScoreNote(*state_, point);
        return;
    }
    if (!state_->Mode().BeginScoreSelection(*state_, point))
        if (state_->ReportRefusal(state_->Mode().EditScore(*state_, point, false)))
            return;
    if (doubleClick)
        state_->ReportRefusal(state_->Mode().ActivateScore(*state_, point));
}

void EditorComposeTab::OpenToolMenu(const EditorToolMenu &menu)
{
    CloseToolMenu();
    // Opening the list ends a long note being placed, as choosing another tool does; the note selection stays.
    static_cast<void>(state_->Mode().CancelPlacement());
    std::vector<PopupMenuItem> items;
    for (std::size_t index = 0; index < menu.items.size(); ++index)
        items.push_back({menu.items[index], false, {}, menu.checked == index});
    EditorForm &form = FormOf();
    form.Place(tools_.menuAnchor, menu.anchor);
    Visual2DNode *anchor = form.Node(tools_.menuAnchor);
    if (anchor == nullptr)
        return;
    const float scale = view_.FrameLayout().scale;
    PopupMenuStyle style = view_.Theme().Editor().menu;
    style.list = style.list.Scaled(scale);
    style.width *= scale;
    // Below the button's left end (Canvas coordinates, Y up).
    const Rect bounds = anchor->BoundsInCanvas();
    const OverlayId overlay = OpenPopupMenu(view_.Overlays(), *anchor, {bounds.x, bounds.y}, items, style);
    if (overlay != 0)
        toolMenu_ = ToolMenu{menu.group, overlay};
}

void EditorComposeTab::CloseToolMenu() noexcept
{
    // The Canvas is there while the heads node is (Initialize..Shutdown).
    const bool live = headsNode_ != nullptr;
    if (toolMenu_.has_value() && live)
        static_cast<void>(view_.Overlays().Close(toolMenu_->overlay));
    toolMenu_.reset();
}

IEditorTab::Answer EditorComposeTab::Handle(const Action &action, const EditorActionContext &context)
{
    // The variant menu reports from its anchor: a choice makes that variant the tool, a dismissal only closes it.
    const Visual2DNode *anchor = FormOf().Node(tools_.menuAnchor);
    if (anchor != nullptr && action.source == anchor->Id())
    {
        const std::optional<ToolMenu> menu = std::exchange(toolMenu_, std::nullopt);
        if (const auto chosen = action.SelectedIndex(); chosen.has_value() && menu.has_value())
            state_->Mode().ChooseToolVariant(context.state, menu->group, *chosen);
        return {true, {}};
    }
    if (auto answer = EditorFormTab::Handle(action, context); answer.handled)
        return answer;
    if (!heads_.has_value())
        return {};
    auto answer = heads_->Handle(action, context);
    return {answer.handled, std::move(answer.refused)};
}

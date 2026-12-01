#include "App/AssetPaths.h"
#include "../EditorTimeAxis.h"
#include "EditorComposeTab.h"
#include <algorithm>
#include <format>
#include <span>
#include <sstream>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;
using layout::Channel;

namespace
{
    std::wstring PositionLabel(const MusicalTimeline &timeline, double milliseconds)
    {
        const auto whole = std::max(0.0L, timeline.WholeNotesAtTime(Microseconds(milliseconds)));
        const auto position = timeline.PositionAtWholeNotes(
            Rational{static_cast<std::int64_t>(std::floor(whole * 16)), 16});
        return std::format(L"{} · {}", position.measure + 1, Wide(Fraction(position.fraction)));
    }
} // namespace

void EditorComposeTab::Build()
{
    const auto view = state_.Score().View();
    const bool realtime = view == ComposeView::Realtime;
    if (realtime)
    {
        DrawHeads();
        DrawRuler();
        DrawChannels();
    }
    state_.Mode().DrawChart(view_, state_, texts_);
    if (realtime)
    {
        DrawCutsAndRange();
        // The current time crosses the ruler, lane and channels at the judgement line.
        const auto areas = Areas();
        Box({areas.judgeX - 1, layout::TrackTop, 2, layout::ChannelsBottom - layout::TrackTop}, theme::Sun);
        Box({areas.judgeX - 4, layout::TrackTop, 8, 4}, theme::Sun);
    }
    if (state_.Mode().HasPendingPlacement() && view != ComposeView::Preview)
        Label({layout::HeadWidth + 12, layout::FooterTop - 30, ContentRight() - layout::HeadWidth - 24, 24},
              std::wstring(Texts().finishLongNote), {13, theme::Brand, TextAlignment::Leading, 700});
    DrawPanel();
    DrawToolRow();
    state_.Mode().DrawToolMenu(view_, state_, texts_);
}

void EditorComposeTab::DrawToolRow()
{
    Box({0, layout::BodyTop, frame_.width, layout::ToolRowHeight}, theme::Surface);
    Box({0, layout::BodyTop, frame_.width, layout::ToolRowHeight}, {1, 1, 1, .5F});
    Box({0, layout::TrackTop - 1, frame_.width, 1}, theme::RuleStrong);
    float x = layout::ViewTabsLeft;
    const auto current = state_.Score().View();
    // View tab captions in ComposeView order.
    const std::array<std::string_view, ComposeViewCount> views{"Editor.realtime", "Editor.overview", "Editor.preview"};
    for (std::size_t i = 0; i < views.size(); ++i)
    {
        const auto view = static_cast<ComposeView>(i);
        const std::wstring caption(texts_.Get(views[i]));
        const float w = EstimateTextWidth(caption, 14) + 2;
        const Rect r{x, layout::BodyTop, w, 40};
        const bool on = view == current;
        Label(r, caption, {14, on ? theme::BrandText : theme::Caption, TextAlignment::Leading, 800});
        if (on)
            Box({r.x, r.y + r.height - 3, r.width, 3}, theme::Brand);
        Control(r, [view](const EditorActionContext &context) {
            view == ComposeView::Preview ? context.state.SetPreview()
                                         : context.state.SetRealtime(view == ComposeView::Realtime);
        });
        x += w + layout::ViewTabGap;
    }
    // Preview is read-only: no note tools or beat grid.
    if (current == ComposeView::Preview)
        return;
    state_.Mode().DrawTools(view_, state_, texts_);
    DrawBeatControl();
    if (current == ComposeView::Score)
        DrawLineBreakToggle();
}

void EditorComposeTab::DrawLineBreakToggle()
{
    // --- starts a new score row at the cursor's measure; lit while that measure already starts one.
    const float middle = layout::BodyTop + layout::ToolRowHeight * .5F;
    Button({layout::LineBreakLeft, middle - 16, layout::LineBreakWidth, 32},
           L"---  " + std::wstring(texts_.Get("Editor.lineBreak")), [](const EditorActionContext &context) { context.state.ReportRefusal(context.state.ToggleSystemBreak()); },
           state_.HasSystemBreakAtCursor());
}

void EditorComposeTab::DrawBeatControl()
{
    const float middle = layout::BodyTop + layout::ToolRowHeight * .5F;
    float x = layout::BeatLeft;
    Label({x, middle - 10, 30, 20}, std::wstring(Texts().beatDivider), {13, theme::InkSoft, TextAlignment::Leading, 700});
    x += 38;
    view_.PlaceDivisionSlider({x - 8, middle - 9, layout::BeatSliderWidth + 16, 18});
    const float value = (std::min(state_.Score().division, 16) - 1) / 15.0F;
    Box({x, middle - 2, layout::BeatSliderWidth, 4}, ui_colors::Rgb(0x0F2A47, .14F));
    Box({x, middle - 2, layout::BeatSliderWidth * value, 4}, theme::Brand);
    Box({x + layout::BeatSliderWidth * value - 3, middle - 9, 6, 18}, theme::Brand);
    x += layout::BeatSliderWidth + 10;
    Label({x, middle - 12, 44, 24}, L"1/" + std::to_wstring(state_.Score().division),
          {20, theme::Brand, TextAlignment::Leading, 800, true});
    x += 50;
    Label({x, middle - 10, 16, 20}, L"1/", {14, theme::Caption, TextAlignment::Leading, 800, true});
    const Rect input{x + 16, middle - 16, 84, 32};
    const bool custom = state_.Score().division > 16;
    InputField(input, std::wstring(Texts().beatDivisionDialog), custom ? std::to_wstring(state_.Score().division) : L"",
               [](const EditorActionContext &context, const std::string &typed) -> std::optional<std::string> {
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
               },
               true, false);
}

MusicalPosition EditorComposeTab::HeadPosition() const
{
    const auto &timeline = state_.Document().Timeline();
    const auto whole = std::max(0.0L, timeline.WholeNotesAtTime(Microseconds(state_.TimeMilliseconds())));
    return timeline.PositionAtWholeNotes(Rational{static_cast<std::int64_t>(std::floor(whole * 1024)), 1024});
}

void EditorComposeTab::DrawHeads()
{
    const float bottom = layout::FooterTop;
    Box({0, layout::TrackTop, layout::HeadWidth, bottom - layout::TrackTop}, {1, 1, 1, .62F});
    Box({layout::HeadWidth - 1, layout::TrackTop, 1, bottom - layout::TrackTop}, theme::RuleStrong);
    Box({0, layout::TrackTop, layout::HeadWidth, layout::RulerHeight}, ui_colors::Rgb(0xEAF1FA, .97F));
    Box({0, layout::LaneTop - 1, layout::HeadWidth, 1}, theme::Rule);
    Label({0, layout::TrackTop, layout::HeadWidth - 10, layout::RulerHeight},
          PositionLabel(state_.Document().Timeline(), state_.TimeMilliseconds()),
          {14, theme::Brand, TextAlignment::Trailing, 800, true});

    // Lane head: name and note count above, the note spacing −/+ below.
    const float laneTop = layout::LaneTop, laneHeight = layout::LaneHeight;
    const bool notesOpen = state_.Panel() == Channel::Notes;
    Box({0, laneTop, layout::HeadWidth, laneHeight}, theme::Brand);
    Image({0, laneTop, layout::HeadWidth, laneHeight}, EditorSound(view_.Skin(), L"LaneHead.png"), White);
    const Rect button{0, laneTop, layout::HeadButtonWidth, laneHeight};
    Box(button, notesOpen ? theme::Brand : Color{1, 1, 1, .1F});
    if (notesOpen)
        Box({0, laneTop, 4, laneHeight}, theme::Sun);
    Icon({9, laneTop + (laneHeight - 18) * .5F, 18, 18}, L"music", White);
    // The icon column and the caption row open the Notes panel; the spacing controls below keep their own clicks.
    const auto toggleNotes = [notesOpen](const EditorActionContext &context) {
        notesOpen ? context.state.ClosePanel() : context.state.OpenPanel(Channel::Notes);
    };
    Control(button, toggleNotes);
    Control({layout::HeadButtonWidth, laneTop, layout::HeadWidth - layout::HeadButtonWidth, 40}, toggleNotes);
    const float left = layout::HeadButtonWidth + 8, right = layout::HeadWidth - 10;
    Label({left, laneTop + 10, 80, 20}, std::wstring(texts_.Get("Editor.channelNotes")), {14, White, TextAlignment::Leading, 700});
    Label({right - 60, laneTop + 10, 60, 20}, notes_.HeadValue({}), {14, theme::Sun, TextAlignment::Trailing, 800, true});
    Label({left, laneTop + 78, 100, 16}, std::wstring(Texts().realtimeZoom), {12, {1, 1, 1, .62F}, TextAlignment::Leading, 700});
    const float controlTop = laneTop + laneHeight - 14 - 28;
    const Rect narrower{left, controlTop, 30, 28}, wider{right - 30, controlTop, 30, 28};
    Box(narrower, {1, 1, 1, .12F});
    Box(wider, {1, 1, 1, .12F});
    Label(narrower, L"−", {16, White, TextAlignment::Center, 800});
    Label(wider, L"+", {16, White, TextAlignment::Center, 800});
    Label({narrower.x + 30, controlTop, wider.x - narrower.x - 30, 28},
          std::format(L"{}%", std::lround(state_.Score().realtimeZoom * 100)), {16, White, TextAlignment::Center, 800, true});
    Control(narrower, [](const EditorActionContext &context) { StepSpacing(context.state, -1); });
    Control(wider, [](const EditorActionContext &context) { StepSpacing(context.state, 1); });

    // The lane's head (Notes) is drawn above with its spacing controls; the other channels follow in order.
    const auto cursor = HeadPosition();
    for (auto *channel : std::span(channels_).subspan(1))
        channel->DrawHead(cursor);
}

void EditorComposeTab::StepSpacing(EditorWorkspace &state, int direction)
{
    const auto &levels = EditorScoreState::SpacingLevels;
    const double current = state.Score().realtimeZoom;
    // Move to the next listed level beyond the current spacing.
    auto next = direction > 0 ? std::ranges::upper_bound(levels, current + 1e-9)
                              : std::ranges::lower_bound(levels, current - 1e-9);
    if (direction < 0)
    {
        if (next == levels.begin())
            return;
        --next;
    }
    if (next == levels.end())
        return;
    state.ReportRefusal(state.SetRealtimeZoom(*next));
}

void EditorComposeTab::DrawRuler()
{
    const float right = ContentRight();
    const Rect ruler{layout::HeadWidth, layout::TrackTop, right - layout::HeadWidth, layout::RulerHeight};
    Box(ruler, ui_colors::Rgb(0xEAF1FA, .97F));
    Box({ruler.x, ruler.y + ruler.height - 1, ruler.width, 1}, ui_colors::Rgb(0x1F4C99, .25F));
    // Channel rows alternate light washes under the shared time axis.
    for (std::size_t i = 1; i < layout::ChannelCount; ++i)
    {
        const auto channel = static_cast<Channel>(i);
        const float top = layout::ChannelTop(channel), h = layout::ChannelHeight(channel);
        Box({ruler.x, top, ruler.width, h}, {1, 1, 1, i % 2 ? .8F : .6F});
        Box({ruler.x, top + h - 1, ruler.width, 1}, ui_colors::Rgb(0x1F4C99, .14F));
    }

    const auto &timeline = state_.Document().Timeline();
    const auto areas = Areas();
    const auto axis = EditorTimeAxis::Realtime(timeline, state_.Score().realtimeZoom, areas.judgeX,
                                               state_.TimeMilliseconds());
    const int division = state_.Score().division;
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
                measureStart ? theme::Brand : ui_colors::Rgb(0x1F4C99, beat ? .55F : .25F));
            if (beat)
                Box({x, channelsTop, 1, layout::ChannelsBottom - channelsTop},
                    ui_colors::Rgb(0x1F4C99, measureStart ? .28F : .09F));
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
    if (!state_.Panel())
        return;
    auto &channel = *channels_[static_cast<std::size_t>(*state_.Panel())];
    DrawPanelHeader(std::wstring(texts_.Get(channel.CaptionKey())));
    channel.DrawPanel(PanelBody());
}

void EditorComposeTab::UpdateKeys(const InputState &input)
{
    state_.Mode().HandleToolKeys(state_, input);
}

void EditorComposeTab::Wheel(int direction, std::optional<Point> point, bool control)
{
    // Over the open panel the wheel scrolls its list; elsewhere Ctrl changes the realtime spacing.
    const bool overPanel = point && state_.Panel() && point->x >= frame_.width - layout::InspectorWidth;
    if (overPanel)
        state_.listOffset = static_cast<std::size_t>(
            std::max<std::int64_t>(0, static_cast<std::int64_t>(state_.listOffset) + direction));
    else if (control && state_.Score().View() == ComposeView::Realtime)
        StepSpacing(state_, -direction);
    else
        state_.ReportRefusal(state_.Mode().ScrollScore(state_, direction));
}

bool EditorComposeTab::UpdatePointer(const InputState &input, Point point)
{
    if (state_.Mode().UpdateScoreSelection(state_, point, !input.IsMouseButtonDown(MouseButton::Left)))
        return true;
    if (input.WasMouseButtonPressed(MouseButton::Right))
    {
        if (state_.Mode().OpenToolMenu(point))
            state_.RequestRebuild();
        else if (state_.ReportRefusal(state_.Mode().EditScore(state_, point, true)))
            return true; // The refused erase was this press; nothing else takes it.
    }
    return false;
}

void EditorComposeTab::Press(const InputState &input, Point point, bool doubleClick)
{
    // Alt+click picks notes one by one, like Ctrl+click in Explorer; it neither edits nor starts a range.
    if (input.IsKeyDown(VK_LMENU) || input.IsKeyDown(VK_RMENU))
    {
        state_.Mode().ToggleScoreNote(state_, point);
        return;
    }
    if (!state_.Mode().BeginScoreSelection(state_, point))
        if (state_.ReportRefusal(state_.Mode().EditScore(state_, point, false)))
            return;
    if (doubleClick)
        state_.ReportRefusal(state_.Mode().ActivateScore(state_, point));
}

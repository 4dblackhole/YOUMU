#include "EditorTransport.h"
#include "EditorChangeMarks.h"
#include "EditorTime.h"
#include "EditorVisual.h"
#include "Presentation/UiColors.h"
#include "EditorLayout.h"
#include "EditorNodes.h"
#include "Presentation/DisplayText.h"
#include "Presentation/UiKit.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string_view>

using namespace PhantomCore;
using editor_nodes::Line;
using editor_nodes::Within;
namespace layout = editor_layout;

namespace
{
    constexpr std::int32_t RowZ = 3, MarksZ = 1;
    constexpr float RuleThickness = 1, RowHeight = layout::TransportHeight, Middle = RowHeight * .5F;
    // The timeline's thumb travels between these insets of the drawn track.
    constexpr float TimelineInset = 4;
    constexpr double RateUnit = 1, RateTolerance = 1e-9;
    // The view tabs' captions in ComposeView order.
    constexpr std::array<std::string_view, ComposeViewCount> ViewKeys{"Editor.realtime", "Editor.overview",
                                                                          "Editor.preview"};

    // A control height high at x, centred on the row (so the same from the row's top and from its bottom).
    [[nodiscard]] constexpr Rect Centred(const float x, const float width, const float height) noexcept
    {
        return {x, Middle - height * .5F, width, height};
    }

    void ChooseView(const EditorActionContext &context, const std::size_t index)
    {
        context.state.ShowView(static_cast<ComposeView>(index));
    }
} // namespace

EditorTransport::EditorTransport(const UiTheme &theme) noexcept
    : theme_(theme),
      watches_{{EditorRevisionWatch{EditorChange::Layout}, EditorRevisionWatch{EditorChange::Transport},
                EditorRevisionWatch{EditorChange::Time, EditorChange::Transport, EditorChange::Document,
                                    EditorChange::Timeline},
                EditorRevisionWatch{EditorChange::Document, EditorChange::Timeline}}}
{
}

void EditorTransport::Initialize(Visual2DNode &frame, TextCatalog &texts, EditorTransportCommands commands)
{
    texts_ = texts;
    frame_ = frame;
    row_ = CreatePanel(frame, {0, 0, layout::BaseWidth, RowHeight}, "Editor.Transport");
    row_->SetZIndex(RowZ);
    topRule_ = CreatePanel(*row_, {}, "Editor.Transport.TopRule");
    bottomRule_ = CreatePanel(*row_, {}, "Editor.Transport.BottomRule");
    viewsRule_ = CreatePanel(*row_, {}, "Editor.Transport.ViewsRule");
    rateFrame_ = CreatePanel(*row_, {}, "Editor.Rate.Frame");
    timeline_ = ui_kit::Slider(theme_->Transport().timeline, *row_, {}, {0, 1, 0}, 0, 0, "Editor timeline");
    marks_ = row_->CreateChild("Editor.Timeline.Marks");
    marks_->AddComponent<EditorVisual>();
    marks_->SetZIndex(MarksZ);
    length_ = CreateLabel(*row_, {}, L"", "Editor.Length");
    Declare(std::move(commands));
    Restyle();
}

void EditorTransport::Declare(EditorTransportCommands commands)
{
    const auto &looks = theme_->Transport();
    form_.emplace(*theme_, *row_);
    EditorForm &form = *form_;
    controls_.views = form.Tabs({}, {}, looks.views, layout::ViewTabGap, ChooseView);
    controls_.play = form.Button({}, L"", looks.play, std::move(commands.playPause));
    controls_.first = form.Button({}, L"", looks.firstNote, [](const EditorActionContext &context) {
        context.state.ReportRefusal(context.state.SeekFirstNote());
    });
    controls_.last = form.Button({}, L"", looks.lastNote, [](const EditorActionContext &context) {
        context.state.ReportRefusal(context.state.SeekLastNote());
    });
    controls_.slower = form.Button({}, std::wstring(display_text::Minus), looks.rateStep, std::move(commands.slower));
    controls_.rate = form.Button({}, L"", looks.rate, std::move(commands.resetRate));
    controls_.faster = form.Button({}, std::wstring(display_text::Plus), looks.rateStep, std::move(commands.faster));
    controls_.time = form.Field({}, L"", true, NumberCommit([](EditorWorkspace &state, const double milliseconds) {
        return state.Seek(milliseconds);
    }));
    controls_.metronome =
        form.Switch({}, L"", looks.metronome, [](const EditorActionContext &context, const bool on) {
            if (context.state.Metronome().Enabled() != on)
                context.state.ToggleMetronome();
        });
}

void EditorTransport::Restyle()
{
    if (row_ == nullptr)
        return;
    const auto &looks = theme_->Transport();
    const auto tint = [](Visual2DNode &node, const Color colour) {
        node.GetComponent<SpriteVisualComponent>()->SetTint(colour);
    };
    tint(*row_, looks.fill);
    for (Visual2DNode *rule : {topRule_.Get(), bottomRule_.Get(), viewsRule_.Get(), rateFrame_.Get()})
        tint(*rule, theme_->Editor().rule);
    ui_kit::SliderOf(*timeline_).SetStyle(looks.timeline);
    form_->SetLook(controls_.first, looks.firstNote);
    form_->SetLook(controls_.last, looks.lastNote);
    // The other controls' looks (play and pause, the rate's) go in as their part shows again.
    watches_.Forget();
}

void EditorTransport::Shutdown() noexcept
{
    form_.reset();
    controls_ = {};
    // The row's id is kept and every borrow into it ends before the frame removes it.
    const auto row = row_ ? std::optional<NodeId>{row_->Id()} : std::nullopt;
    for (auto *node : {&row_, &topRule_, &bottomRule_, &viewsRule_, &rateFrame_, &timeline_, &length_, &marks_})
        node->Reset();
    if (row)
        static_cast<void>(frame_->RemoveChild(*row));
    frame_.Reset();
    texts_.Reset();
}

void EditorTransport::Resize(const float frameWidth)
{
    width_ = frameWidth;
    if (row_ == nullptr)
        return;
    row_->SetBounds({-width_ * .5F, layout::Height * .5F - layout::TransportTop - RowHeight, width_, RowHeight});
    topRule_->SetBounds({0, RowHeight - RuleThickness, width_, RuleThickness});
    bottomRule_->SetBounds({0, 0, width_, RuleThickness});
    watches_.Forget();
}

void EditorTransport::Refresh(EditorWorkspace &state)
{
    if (row_ == nullptr)
        return;
    const auto moved = [&](const Part part) {
        return watches_.Moved(part, state.Revisions(), texts_->Revision(), width_);
    };
    if (moved(Part::Views))
        ShowViews(state);
    if (moved(Part::Range))
        ShowRange(state);
    if (moved(Part::Controls))
        ShowControls(state);
    if (moved(Part::Time))
        ShowTime(state);
}

std::vector<Tab> EditorTransport::ViewTabs(const bool enabled) const
{
    std::vector<Tab> tabs;
    for (const auto key : ViewKeys)
        tabs.push_back(editor_nodes::CaptionTab(std::wstring(texts_->Get(key)), theme_->Transport().views, enabled));
    return tabs;
}

void EditorTransport::ShowViews(const EditorWorkspace &state)
{
    // The views are Compose's: the other tabs show them off, the chosen one's underline too.
    const bool on = state.Tab() == EditorTab::Compose;
    auto tabs = ViewTabs(on);
    Place(editor_nodes::TabsWidth(tabs, layout::ViewTabGap));
    TabStyle look = theme_->Transport().views;
    look.gap = layout::ViewTabGap;
    if (!on)
        look.underline = look.disabledText;
    ui_kit::TabsOf(*form_->Node(controls_.views)).SetStyle(std::move(look));
    form_->SetTabs(controls_.views, std::move(tabs));
    form_->SetChosen(controls_.views, static_cast<std::size_t>(state.Score().View()));
}

void EditorTransport::Place(const float viewTabsWidth)
{
    EditorForm &form = *form_;
    const float viewsWidth = std::max(layout::ViewsWidth, layout::ViewTabsLeft * 2 + viewTabsWidth);
    form.Place(controls_.views, {layout::ViewTabsLeft, 0, viewTabsWidth, RowHeight});
    viewsRule_->SetBounds({viewsWidth - RuleThickness, 0, RuleThickness, RowHeight});

    float x = viewsWidth + layout::ControlGap;
    for (const auto button : {controls_.play, controls_.first, controls_.last})
    {
        form.Place(button, Centred(x, layout::PlaySize, layout::PlaySize));
        x += layout::PlaySize;
    }
    x += layout::ControlGap;
    form.Place(controls_.time, Centred(x, layout::TimeWidth, layout::ControlHeight));
    x += layout::TimeWidth + layout::ControlGap;

    constexpr float RateWidth = layout::RateStepWidth * 2 + layout::RateValueWidth;
    rateFrame_->SetBounds(Centred(x - RuleThickness, RateWidth + RuleThickness * 2,
                                  layout::ControlHeight + RuleThickness * 2));
    form.Place(controls_.slower, Centred(x, layout::RateStepWidth, layout::ControlHeight));
    form.Place(controls_.rate, Centred(x + layout::RateStepWidth, layout::RateValueWidth, layout::ControlHeight));
    form.Place(controls_.faster, Centred(x + layout::RateStepWidth + layout::RateValueWidth, layout::RateStepWidth,
                                         layout::ControlHeight));
    x += RateWidth + layout::TransportGap;

    const auto &metronome = theme_->Transport().metronome;
    const std::wstring caption(texts_->Get("Editor.metronome"));
    const float metronomeWidth =
        EstimateTextWidth(caption, metronome.caption.size) + metronome.captionGap + metronome.trackSize.width;
    form.SetText(controls_.metronome, caption);
    form.Place(controls_.metronome, Centred(x, metronomeWidth, RowHeight));
    x += metronomeWidth + layout::TransportGap;

    const float lengthX = width_ - layout::TransportGap - layout::LengthWidth;
    const float timelineWidth = std::max(layout::MinimumTimeline, lengthX - layout::TransportGap - x);
    timeline_->SetBounds(Centred(x + TimelineInset, timelineWidth - TimelineInset * 2, layout::TimelineHeight));
    marks_->SetBounds(timeline_->Bounds());
    length_->SetBounds(Line({lengthX, 0, layout::LengthWidth, RowHeight}, theme_->Transport().length.size, RowHeight));
}

void EditorTransport::ShowRange(EditorWorkspace &state)
{
    range_ = state.TimelineRangeMilliseconds();
    editor_nodes::ShowText(theme_->Fonts(), *length_, editor_nodes::TimeText(range_.second), theme_->Transport().length,
                           TextAlignment::Leading);
    ShowMarks(state);
}

void EditorTransport::ShowMarks(EditorWorkspace &state)
{
    // Where the thumb's middle passes: the timeline less half its knob at each end. Ticks above the track, the band
    // under it (the node's own coordinates are Y-up from its bottom-left).
    constexpr float TickWidth = 1, TickHeight = 5, TickRise = 4, BandHeight = 3, BandDrop = 5, ShortestBand = 2;
    constexpr Color HighlightBand = ui_colors::Faded(ui_colors::theme::Highlight, .75F);
    auto &visual = *marks_->GetComponent<EditorVisual>();
    visual.Clear();
    const Size size = marks_->NodeSize();
    const float knob = theme_->Transport().timeline.knobSize.width, track = size.width - knob;
    const auto [begin, end] = range_;
    const double length = std::max(end - begin, 1.0);
    const auto &timeline = state.Document().Timeline();
    const auto x = [&](const RhythmTime time) {
        const double milliseconds = static_cast<double>(time.count()) / 1000.0;
        return knob * .5F + static_cast<float>(std::clamp((milliseconds - begin) / length, 0.0, 1.0)) * track;
    };
    const float middle = size.height * .5F;
    for (const auto &[from, to] : HighlightSpans(state.AutomationTrack(EffectCommandType::Highlight, {}, true), Microseconds(end)))
        visual.AddRectangle(
            {x(from), middle - BandDrop - BandHeight, std::max(ShortestBand, x(to) - x(from)), BandHeight},
            HighlightBand, 0);
    // The rows from the bottom up: a higher row's tick stands over a lower one's.
    const auto choices = state.Mode().SoundChoices(*texts_);
    const auto marks = ChangeMarks(state.Document(), theme_->Compose(), choices);
    for (auto mark = marks.rbegin(); mark != marks.rend(); ++mark)
        visual.AddRectangle({std::round(x(timeline.Compile(mark->position))), middle + TickRise, TickWidth, TickHeight},
                            mark->color, 0);
    visual.Finish();
}

void EditorTransport::ShowControls(const EditorWorkspace &state)
{
    const auto &looks = theme_->Transport();
    EditorForm &form = *form_;
    form.SetLook(controls_.play, state.Playing() ? looks.pause : looks.play);
    const bool changed = std::abs(state.PlaybackRate() - RateUnit) > RateTolerance;
    form.SetLook(controls_.rate, changed ? looks.changedRate : looks.rate);
    form.SetText(controls_.rate,
                 std::format(L"{:.2f}{}", state.PlaybackRate(), texts_->Get(display_text::MultiplierSuffixKey)));
    form.SetOn(controls_.metronome, state.Metronome().Enabled());
    // While playing the field shows the running time and takes no typing.
    form.SetEnabled(controls_.time, !state.Playing());
}

void EditorTransport::ShowTime(const EditorWorkspace &state)
{
    const double now = state.TimeMilliseconds();
    // Paused, it shows whole milliseconds; a typed fraction still seeks there.
    form_->SetText(controls_.time, state.Playing() ? editor_nodes::TimeText(now) : editor_nodes::WholeNumberText(now));
    const auto [begin, end] = range_;
    const double fraction = end > begin ? std::clamp((now - begin) / (end - begin), 0.0, 1.0) : 0.0;
    ui_kit::SliderOf(*timeline_).SetValue(static_cast<float>(fraction));
}

EditorForm::Answer EditorTransport::Handle(const Action &action, const EditorActionContext &context)
{
    if (row_ == nullptr)
        return {};
    if (action.source != timeline_->Id())
        return form_->Handle(action, context);
    SeekTimeline(action, context);
    return {true, {}};
}

void EditorTransport::SeekTimeline(const Action &action, const EditorActionContext &context) const
{
    // Dragging seeks at every change, as a press on the track does.
    if (action.Type() != ActionType::ValueChanged)
        return;
    const auto [begin, end] = context.state.TimelineRangeMilliseconds();
    const double value = ui_kit::SliderOf(*timeline_).Value();
    context.state.ReportRefusal(context.state.Seek(std::round(std::lerp(begin, end, value))));
}

std::optional<EditorMessage> EditorTransport::Update(const EditorActionContext &context)
{
    return form_.has_value() ? form_->Update(context) : std::nullopt;
}

bool EditorTransport::Editing() const
{
    return form_.has_value() && form_->Editing();
}

bool EditorTransport::Contains(const Visual2DNode &node) const noexcept
{
    return editor_nodes::IsWithin(node, row_.Get());
}

Visual2DNode *EditorTransport::Node(EditorForm::Id Controls::*const control) const noexcept
{
    return form_.has_value() ? form_->Node(controls_.*control) : nullptr;
}

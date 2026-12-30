#include "ReplayControls.h"
#include "GameLog/GameLog.h"
#include "Presentation/DisplayText.h"
#include "Presentation/UiKit.h"
#include "Presentation/UiCanvas.h"

#include <Windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <utility>

using namespace PhantomCore;

namespace
{
    // Logical units of the 1280x720 screen (UI.md, Replay). The strip is 48 high along the bottom edge: Back in its
    // corner, the transport, the bar between its two times, and the speed at the right end.
    constexpr float StripHeight = 48, StripRight = 24, Gap = 10, RuleThickness = 1;
    constexpr float BackWidth = 124, BackGap = 8, ButtonWidth = 44, ButtonHeight = 40;
    constexpr float RateStepWidth = 34, RateValueWidth = 62, RateHeight = 36, RateWidth = RateStepWidth * 2 + RateValueWidth;
    constexpr float MinimumTimeWidth = 32, TimeSlack = 4, MinimumBar = 40;
    constexpr float TagLeft = 32, TagTop = 92, TagHeight = 28, TagPaddingLeft = 12, TagPaddingRight = 14;
    // The knob follows the time once it would move this much (logical units); most frames move it less.
    constexpr float KnobStep = 0.25F;
    constexpr double SpeedTolerance = 1e-6;
    constexpr std::int64_t MicrosecondsPerSecond = 1'000'000;

    [[nodiscard]] bool SameSpeed(const double left, const double right) noexcept
    {
        return std::abs(left - right) < SpeedTolerance;
    }

    // The next speed in direction (-1 or 1); none at the last one.
    [[nodiscard]] std::optional<double> NextSpeed(const double speed, const int direction) noexcept
    {
        const double steps = std::round(speed / replay_controls::SpeedStep) + direction;
        const double next = std::clamp(steps * replay_controls::SpeedStep, replay_controls::MinimumSpeed,
                                       replay_controls::MaximumSpeed);
        return SameSpeed(next, speed) ? std::nullopt : std::optional{next};
    }

    // Where one 5 second jump in direction (-1 or 1) leads; none when it would not move.
    [[nodiscard]] std::optional<RhythmTime> JumpTarget(const ReplayControlsState &state, const int direction) noexcept
    {
        if (state.span.Empty())
            return std::nullopt;
        // A time outside the bar never jumps the other way.
        const RhythmTime first = std::min(state.span.start, state.time), last = std::max(state.span.end, state.time);
        const RhythmTime target = std::clamp(state.time + replay_controls::JumpLength * direction, first, last);
        return target == state.time ? std::nullopt : std::optional{target};
    }

    // The time at value, a share of the bar.
    [[nodiscard]] RhythmTime TimeAt(const float value, const ReplaySpan &span) noexcept
    {
        const auto way = static_cast<double>((span.end - span.start).count());
        return span.start + RhythmDuration{std::llround(static_cast<double>(value) * way)};
    }

    [[nodiscard]] std::int64_t WholeSeconds(const RhythmTime time) noexcept
    {
        return std::max(time.count(), std::int64_t{}) / MicrosecondsPerSecond;
    }

    void Tint(Visual2DNode &node, const Color color)
    {
        auto &sprite = *node.GetComponent<SpriteVisualComponent>();
        sprite.SetTint(color);
        sprite.SetCornerRadius(0);
    }

    void SetText(Visual2DNode &node, std::wstring text)
    {
        node.GetComponent<TextVisualComponent>()->SetText(std::move(text));
    }

    void SetLook(Visual2DNode &button, const ButtonStyle &look)
    {
        button.GetComponent<ButtonStyleComponent>()->SetStyle(look);
    }
} // namespace

void ReplayControls::Show(const std::span<const PlayControlEvent> controls, const std::uint32_t width,
                          const std::uint32_t height)
{
    width_ = width;
    height_ = height;
    controls_.assign(controls.begin(), controls.end());
    visible_ = true;
    if (!handle_ && !createFailed_)
        CreateCanvas();
    if (!handle_)
        return;
    handle_.Get()->SetViewportSize({static_cast<float>(width), static_cast<float>(height)});
    Build();
    static_cast<void>(handle_.SetVisible(true));
}

void ReplayControls::CreateCanvas()
{
    handle_ = visuals_->CreateOwnedCanvas({ui_canvas::ReferenceSize, CanvasScaleMode::FixedHeight, {}, CanvasOrder});
    if (handle_.Get() != nullptr)
        return;
    // Without a Canvas there are no buttons; the keys still work.
    handle_.Reset();
    createFailed_ = true;
    game_log::Write("Replay controls Canvas was not created; only the keys control the replay.");
}

void ReplayControls::ForgetNodes() noexcept
{
    marks_.Clear();
    hints_.reset();
    nodes_.reset();
    shown_ = {};
}

void ReplayControls::Build()
{
    auto &canvas = *handle_.Get();
    router_.Reset(canvas);
    if (nodes_)
    {
        const std::array old{nodes_->strip->Id(), nodes_->tag->Id()};
        ForgetNodes();
        for (const NodeId id : old)
            static_cast<void>(canvas.RemoveNode(id));
    }
    const auto &looks = theme_->Replay();
    hints_.emplace(canvas, theme_->Tooltip());
    nodes_.emplace();
    BuildStrip(CreatePanel(canvas.AnchorNode(Anchor::BottomLeft), {}, "Replay.Strip"));

    auto &tag = CreatePanel(canvas.AnchorNode(Anchor::TopLeft), {}, "Replay.Tag");
    PaintFill(tag, looks.tag, ControlState::Normal);
    nodes_->tag = tag;
    nodes_->tagText = ui_kit::Label(looks.tagText, tag, L"", TextAlignment::Leading, "Replay.Tag.Text");

    marks_.Create(*nodes_->bar, controls_, *theme_, *texts_);
    textRevision_ = texts_->Revision();
    themeRevision_ = theme_->Revision();
}

void ReplayControls::BuildStrip(Visual2DNode &strip)
{
    const auto &looks = theme_->Replay();
    Nodes &nodes = *nodes_;
    const auto button = [this, &strip](const ButtonStyle &look, const std::string_view textKey, const char *name) {
        return Borrowed<Visual2DNode>(ui_kit::Button(look, strip, {}, std::wstring(texts_->Get(textKey)), name));
    };
    Tint(strip, looks.strip);
    nodes.strip = strip;
    nodes.rule = CreatePanel(strip, {}, "Replay.Rule");
    Tint(*nodes.rule, looks.rule);
    nodes.back = button(looks.back, "Replay.back", "Replay.Back");
    nodes.play = ui_kit::Button(looks.play, strip, {}, L"", "Replay.Play");
    nodes.jumpBack = button(looks.jump, "Replay.jumpBack", "Replay.JumpBack");
    nodes.jumpAhead = button(looks.jump, "Replay.jumpAhead", "Replay.JumpAhead");
    nodes.time = ui_kit::Label(looks.time, strip, L"", TextAlignment::Leading, "Replay.Time");
    nodes.bar = ui_kit::Slider(looks.bar, strip, {}, {0, 1, 0}, 0, 0, "Replay.Bar");
    nodes.length = ui_kit::Label(looks.time, strip, L"", TextAlignment::Trailing, "Replay.Length");
    nodes.rateFrame = CreatePanel(strip, {}, "Replay.RateFrame");
    Tint(*nodes.rateFrame, looks.rule);
    nodes.slower = ui_kit::Button(looks.rateStep, strip, {}, std::wstring(display_text::Minus), "Replay.Slower");
    nodes.rate = ui_kit::Button(looks.rate, strip, {}, L"", "Replay.Rate");
    nodes.faster = ui_kit::Button(looks.rateStep, strip, {}, std::wstring(display_text::Plus), "Replay.Faster");
}

void ReplayControls::PlaceStrip()
{
    if (!nodes_)
        return;
    const Nodes &nodes = *nodes_;
    const float width = handle_.Get()->LogicalSize().width;
    const float lengthText = EstimateTextWidth(nodes.length->GetComponent<TextVisualComponent>()->Text(),
                                               theme_->Replay().time.size);
    const float timeWidth = std::max(MinimumTimeWidth, lengthText + TimeSlack);
    const auto centred = [](const float x, const float w, const float h) {
        return Rect{x, (StripHeight - h) * 0.5F, w, h};
    };
    nodes.strip->SetBounds({0, 0, width, StripHeight});
    nodes.rule->SetBounds({0, StripHeight - RuleThickness, width, RuleThickness});
    nodes.back->SetBounds({0, 0, BackWidth, StripHeight});
    float x = BackWidth + BackGap;
    for (Visual2DNode *button : {nodes.play.Get(), nodes.jumpBack.Get(), nodes.jumpAhead.Get()})
    {
        button->SetBounds(centred(x, ButtonWidth, ButtonHeight));
        x += ButtonWidth;
    }
    x += Gap;
    nodes.time->SetBounds({x, 0, timeWidth, StripHeight});
    x += timeWidth + Gap;

    const float rateX = width - StripRight - RateWidth;
    const float lengthX = rateX - Gap - timeWidth;
    // The whole strip's height takes the press, not only the bar's 8.
    nodes.bar->SetBounds({x, 0, std::max(lengthX - Gap - x, MinimumBar), StripHeight});
    nodes.length->SetBounds({lengthX, 0, timeWidth, StripHeight});
    nodes.rateFrame->SetBounds(centred(rateX - RuleThickness, RateWidth + RuleThickness * 2, RateHeight + RuleThickness * 2));
    nodes.slower->SetBounds(centred(rateX, RateStepWidth, RateHeight));
    nodes.rate->SetBounds(centred(rateX + RateStepWidth, RateValueWidth, RateHeight));
    nodes.faster->SetBounds(centred(rateX + RateStepWidth + RateValueWidth, RateStepWidth, RateHeight));
    marks_.Place(shown_.span.value_or(ReplaySpan{}));
    router_.InvalidateHitTest();
}

void ReplayControls::ShowState(const ReplayControlsState &state)
{
    if (shown_.playing != state.playing)
    {
        const auto &looks = theme_->Replay();
        SetLook(*nodes_->play, state.playing ? looks.pause : looks.play);
        shown_.playing = state.playing;
    }
    ShowSpan(state.span);
    ShowSpeed(state.speed);
    ShowTag(state.tag);
    ShowBar(state);
}

void ReplayControls::ShowSpan(const ReplaySpan &span)
{
    if (shown_.span == span)
        return;
    shown_.span = span;
    SetText(*nodes_->length, display_text::MinutesSeconds(WholeSeconds(span.end)));
    for (Visual2DNode *node : {nodes_->bar.Get(), nodes_->jumpBack.Get(), nodes_->jumpAhead.Get()})
        node->SetEnabled(!span.Empty());
    PlaceStrip();
}

void ReplayControls::ShowSpeed(const double speed)
{
    if (shown_.speed == speed)
        return;
    shown_.speed = speed;
    const auto &looks = theme_->Replay();
    SetLook(*nodes_->rate, SameSpeed(speed, replay_controls::NormalSpeed) ? looks.rate : looks.changedRate);
    SetText(*nodes_->rate, std::format(L"{:.2f}{}", speed, texts_->Get(display_text::MultiplierSuffixKey)));
    nodes_->slower->SetEnabled(NextSpeed(speed, -1).has_value());
    nodes_->faster->SetEnabled(NextSpeed(speed, 1).has_value());
}

void ReplayControls::ShowTag(const std::wstring_view tag)
{
    const auto &look = theme_->Replay().tagText;
    auto &label = *nodes_->tagText->GetComponent<TextVisualComponent>();
    if (label.Text() != tag)
        label.SetText(std::wstring(tag));
    nodes_->tag->SetVisible(!tag.empty());
    // The renderer measures a new text once it drew it; until then its width is estimated.
    const auto measured = label.MeasuredSize();
    const float text = std::ceil(measured ? measured->width : EstimateTextWidth(tag, look.size));
    const float width = TagPaddingLeft + text + TagPaddingRight;
    if (nodes_->tag->NodeSize().width == width)
        return;
    nodes_->tag->SetBounds({TagLeft, -TagTop - TagHeight, width, TagHeight});
    nodes_->tagText->SetBounds({TagPaddingLeft, 0, width - TagPaddingLeft, TagHeight});
}

void ReplayControls::ShowBar(const ReplayControlsState &state)
{
    auto &slider = ui_kit::SliderOf(*nodes_->bar);
    // A drag holds the knob; the replay goes on under it.
    if (slider.IsDragging())
        return;
    const auto next = static_cast<float>(state.span.ShareOf(state.time));
    const bool atEnd = next == 0.0F || next == 1.0F;
    const float way = std::abs(next - slider.Value()) * nodes_->bar->NodeSize().width;
    if (way >= KnobStep || (atEnd && way > 0.0F))
        slider.SetValue(next);
}

void ReplayControls::ShowTime(const ReplayControlsState &state)
{
    const RhythmTime time = Dragging() ? TimeAt(ui_kit::SliderOf(*nodes_->bar).Value(), state.span) : state.time;
    const std::int64_t seconds = WholeSeconds(time);
    if (shown_.seconds == seconds)
        return;
    shown_.seconds = seconds;
    SetText(*nodes_->time, display_text::MinutesSeconds(seconds));
}

bool ReplayControls::Dragging() const
{
    return nodes_ && ui_kit::SliderOf(*nodes_->bar).IsDragging();
}

std::optional<Point> ReplayControls::Pointer(const InputState &input) const
{
    const Size window{static_cast<float>(width_), static_cast<float>(height_)};
    Point position{static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())};
    // A drag goes on past the window's edges, where the bar stops at its ends.
    if (Dragging())
        position = {std::clamp(position.x, 0.0F, window.width), std::clamp(position.y, 0.0F, window.height)};
    else if (!input.IsMouseInsideWindow())
        return std::nullopt;
    return MapScreenPointer(position, window, *handle_.Get());
}

void ReplayControls::EndDrag() noexcept
{
    if (auto *canvas = handle_.Get())
        router_.Reset(*canvas);
}

void ReplayControls::ProcessPointer(const InputState &input, const double deltaSeconds)
{
    const bool down = input.IsMouseButtonDown(MouseButton::Left);
    const bool released = input.WasMouseButtonReleased(MouseButton::Left);
    // The button is up without a release: another window came to the front, and the engine let every button go.
    const bool held = down || released;
    if (!held && Dragging())
        EndDrag();
    const auto position = Pointer(input);
    PointerInput pointer;
    pointer.available = position.has_value();
    pointer.position = position.value_or(Point{});
    pointer.leftButtonDown = down;
    pointer.leftButtonPressed = input.WasMouseButtonPressed(MouseButton::Left);
    pointer.leftButtonReleased = released;
    pointer.elapsedSeconds = deltaSeconds;
    router_.Process(*handle_.Get(), pointer);
    marks_.ShowHint(position, *hints_);
    hints_->Update(input, router_, !Dragging());
}

void ReplayControls::TakeActions(const ReplayControlsState &state, ReplayCommands &commands)
{
    for (const Action &action : handle_.Get()->TakeActions())
    {
        if (action.Type() == ActionType::Clicked)
            TakeClick(action.source, state, commands);
        if (action.Type() == ActionType::ValueCommitted && action.source == nodes_->bar->Id())
            commands.seek = TimeAt(ui_kit::SliderOf(*nodes_->bar).Value(), state.span);
    }
}

void ReplayControls::TakeClick(const NodeId source, const ReplayControlsState &state, ReplayCommands &commands) const
{
    const Nodes &nodes = *nodes_;
    if (source == nodes.back->Id())
        commands.back = true;
    if (source == nodes.play->Id())
        commands.play = !state.playing;
    const int jump = static_cast<int>(source == nodes.jumpAhead->Id()) - static_cast<int>(source == nodes.jumpBack->Id());
    if (jump != 0)
        commands.seek = JumpTarget(state, jump);
    const int step = static_cast<int>(source == nodes.faster->Id()) - static_cast<int>(source == nodes.slower->Id());
    if (step != 0)
        commands.speed = NextSpeed(state.speed, step);
    if (source == nodes.rate->Id() && !SameSpeed(state.speed, replay_controls::NormalSpeed))
        commands.speed = replay_controls::NormalSpeed;
}

void ReplayControls::TakeKeys(const InputState &input, const ReplayControlsState &state, ReplayCommands &commands) const
{
    if (input.WasKeyPressed(VK_SPACE))
        commands.play = !state.playing;
    // The drag decides where the replay goes.
    if (Dragging() || commands.seek.has_value())
        return;
    const int jump = static_cast<int>(input.WasKeyPressed(VK_RIGHT)) - static_cast<int>(input.WasKeyPressed(VK_LEFT));
    if (jump != 0)
        commands.seek = JumpTarget(state, jump);
}

ReplayCommands ReplayControls::Update(const InputState &input, const ReplayControlsState &state, const double deltaSeconds)
{
    ReplayCommands commands;
    if (!visible_)
        return commands;
    if (input.WasKeyPressed(VK_ESCAPE))
    {
        EndDrag();
        commands.back = true;
        return commands;
    }
    if (nodes_)
    {
        if (textRevision_ != texts_->Revision() || themeRevision_ != theme_->Revision())
            Build();
        ShowState(state);
        ProcessPointer(input, deltaSeconds);
        TakeActions(state, commands);
        ShowTime(state);
    }
    TakeKeys(input, state, commands);
    return commands;
}

void ReplayControls::Hide() noexcept
{
    EndDrag();
    if (hints_)
        hints_->Hide();
    static_cast<void>(handle_.SetVisible(false));
    visible_ = false;
}

void ReplayControls::OnResize(const std::uint32_t width, const std::uint32_t height)
{
    width_ = width;
    height_ = height;
    auto *canvas = handle_.Get();
    if (canvas == nullptr)
        return;
    canvas->SetViewportSize({static_cast<float>(width), static_cast<float>(height)});
    PlaceStrip();
}

void ReplayControls::Shutdown() noexcept
{
    Hide();
    ForgetNodes();
    handle_.Reset();
    createFailed_ = false;
    controls_.clear();
}

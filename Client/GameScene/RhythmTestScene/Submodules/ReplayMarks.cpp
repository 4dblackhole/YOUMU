#include "ReplayMarks.h"
#include "Presentation/DisplayText.h"
#include "Presentation/UiKit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <numbers>
#include <string>
#include <string_view>

using namespace PhantomCore;

namespace
{
    enum class MarkShape : std::uint8_t
    {
        None,
        Flag,
        Bracket,
    };
    struct MarkLook
    {
        MarkShape shape{};
        std::string_view nameKey;
        float depth{};
    };
    constexpr float ShallowBracket = 6, DeepBracket = 10;
    // How each control type is drawn, in PlayControlType's order: Pause, Resume, Rewind, Retire, Skip.
    constexpr std::array<MarkLook, static_cast<std::size_t>(LastPlayControlType) + 1> Looks{{
        {MarkShape::Flag, "Replay.pause", 0},
        {MarkShape::Bracket, "Replay.resume", ShallowBracket},
        {MarkShape::Bracket, "Replay.rewind", DeepBracket},
        {},
        {MarkShape::Bracket, "Replay.skip", ShallowBracket},
    }};

    // Logical units of the 1280x720 screen. The flag stands on a stem through the bar, 19 over it; a bracket starts 4
    // under the bar and its arrowhead fills that gap.
    constexpr float FlagSize = 12, StemWidth = 2, FlagRise = 19;
    constexpr float FlagBarWidth = 2, FlagBarHeight = 6, FlagBarLeft = 3, FlagBarRight = 7;
    constexpr float BracketGap = 4, Stroke = 2, ArrowWidth = 8, MinimumBracket = 4;
    // The mark's node also holds the arrowhead, which is wider than the stroke it stands on.
    constexpr float Overhang = (ArrowWidth - Stroke) * 0.5F;
    constexpr float EighthTurn = std::numbers::pi_v<float> * 0.25F;
    // Over the slider's own parts.
    constexpr std::int32_t MarkZ = 1;

    [[nodiscard]] const MarkLook &LookOf(const PlayControlEvent &event) noexcept
    {
        return Looks[static_cast<std::size_t>(event.type)];
    }

    Visual2DNode &Fill(Visual2DNode &parent, const Rect bounds, const Color color, std::string name)
    {
        auto &node = CreatePanel(parent, bounds, std::move(name));
        auto &sprite = *node.GetComponent<SpriteVisualComponent>();
        sprite.SetTint(color);
        sprite.SetCornerRadius(0);
        return node;
    }

    [[nodiscard]] TooltipContent HintOf(const PlayControlEvent &event, const TextCatalog &texts)
    {
        const MarkLook &look = LookOf(event);
        std::wstring when = display_text::MinutesSecondsTenths(event.from.count());
        if (look.shape == MarkShape::Bracket)
            when += std::wstring(display_text::To) + display_text::MinutesSecondsTenths(event.to.count());
        TooltipContent content;
        content.label = std::wstring(texts.Get(look.nameKey));
        content.note = std::move(when);
        return content;
    }

    [[nodiscard]] std::int64_t WayOf(const PlayControlEvent &event) noexcept
    {
        return std::abs(event.to.count() - event.from.count());
    }
} // namespace

void ReplayMarks::Create(Visual2DNode &bar, const std::span<const PlayControlEvent> controls, const UiTheme &theme,
                         const TextCatalog &texts)
{
    Clear();
    bar_ = bar;
    hintArea_ = bar.CreateChild("Replay.HintArea");
    std::vector<PlayControlEvent> shown;
    std::ranges::copy_if(controls, std::back_inserter(shown),
                         [](const PlayControlEvent &event) { return LookOf(event).shape != MarkShape::None; });
    // Where marks lie over each other the first one is on top and gives the hint (ShowHint), so a short bracket inside
    // a long one can still be pointed at.
    std::ranges::stable_sort(shown, {}, WayOf);
    marks_.reserve(shown.size());
    auto order = MarkZ + static_cast<std::int32_t>(shown.size());
    for (const PlayControlEvent &event : shown)
    {
        const MarkLook &look = LookOf(event);
        auto &node = bar.CreateChild("Replay.Mark");
        node.SetZIndex(order--);
        node.SetVisible(false);
        std::optional<Bracket> bracket;
        if (look.shape == MarkShape::Flag)
            CreateFlag(node, theme);
        else
            bracket = CreateBracket(node, look.depth, theme);
        marks_.push_back({event, HintOf(event, texts), Borrowed<Visual2DNode>(node), std::move(bracket)});
    }
}

void ReplayMarks::CreateFlag(Visual2DNode &node, const UiTheme &theme)
{
    const auto &looks = theme.Replay();
    const float height = looks.bar.railHeight + FlagRise;
    node.SetSize({FlagSize, height});
    Fill(node, {(FlagSize - StemWidth) * 0.5F, 0, StemWidth, height}, looks.flag, "Replay.Mark.Stem");
    auto &flag = Fill(node, {0, height - FlagSize, FlagSize, FlagSize}, looks.flag, "Replay.Mark.Flag");
    for (const float left : {FlagBarLeft, FlagBarRight})
        Fill(flag, {left, (FlagSize - FlagBarHeight) * 0.5F, FlagBarWidth, FlagBarHeight}, looks.flagBars,
             "Replay.Mark.FlagBar");
}

ReplayMarks::Bracket ReplayMarks::CreateBracket(Visual2DNode &node, const float depth, const UiTheme &theme)
{
    const Color color = theme.Replay().bracket;
    node.SetSize({0, depth + BracketGap});
    auto &left = Fill(node, {0, 0, Stroke, depth}, color, "Replay.Mark.Left");
    auto &right = Fill(node, {0, 0, Stroke, depth}, color, "Replay.Mark.Right");
    auto &bottom = Fill(node, {}, color, "Replay.Mark.Bottom");
    // The arrowhead is the upper half of a square stood on its corner.
    auto &arrow = node.CreateChild("Replay.Mark.Arrow");
    arrow.SetBounds({0, depth, ArrowWidth, BracketGap});
    arrow.SetClipRect({0, 0, ArrowWidth, BracketGap});
    constexpr float Side = ArrowWidth / std::numbers::sqrt2_v<float>;
    auto &head = Fill(arrow, {0, 0, Side, Side}, color, "Replay.Mark.ArrowHead");
    head.SetPivot({0.5F, 0.5F});
    head.Transform().SetRotationRollPitchYaw(0.0F, 0.0F, EighthTurn);
    head.SetPosition({ArrowWidth * 0.5F, 0});
    return {Borrowed<Visual2DNode>(left), Borrowed<Visual2DNode>(right), Borrowed<Visual2DNode>(bottom),
            Borrowed<Visual2DNode>(arrow)};
}

void ReplayMarks::Place(const ReplaySpan &span)
{
    if (!bar_)
        return;
    const Size bar = bar_->NodeSize();
    const SliderStyle &style = ui_kit::SliderOf(*bar_).Style();
    // The bar's times run between the knob's middles at the two ends.
    const float first = style.knobSize.width * 0.5F, way = std::max(bar.width - style.knobSize.width, 0.0F);
    const float railBottom = (bar.height - style.railHeight) * 0.5F;
    const auto x = [first, way, &span](const RhythmTime time) {
        return first + way * static_cast<float>(span.ShareOf(time));
    };
    const bool placed = !span.Empty();
    // The pointed mark moves: the next ShowHint places its hint again.
    hinted_.reset();
    for (const Mark &mark : marks_)
    {
        mark.node->SetVisible(placed);
        if (!placed)
            continue;
        if (mark.bracket)
            PlaceBracket(mark, x(mark.event.from), x(mark.event.to), railBottom);
        else
            mark.node->SetPosition({x(mark.event.from) - FlagSize * 0.5F, railBottom});
    }
}

void ReplayMarks::PlaceBracket(const Mark &mark, const float from, const float to, const float railBottom)
{
    const Bracket &bracket = *mark.bracket;
    const float height = mark.node->NodeSize().height;
    const float width = std::max(std::abs(from - to) + Stroke, MinimumBracket);
    mark.node->SetBounds({std::min(from, to) - Stroke * 0.5F - Overhang, railBottom - height, width + Overhang * 2, height});
    bracket.left->SetPosition({Overhang, 0});
    bracket.right->SetPosition({Overhang + width - Stroke, 0});
    bracket.bottom->SetBounds({Overhang, 0, width, Stroke});
    bracket.arrow->SetPosition({to <= from ? 0.0F : width - Stroke, height - BracketGap});
}

void ReplayMarks::ShowHint(const std::optional<Point> pointer, Tooltip &hints)
{
    if (!hintArea_)
        return;
    std::optional<std::size_t> pointed;
    // Outside the bar no mark is looked at.
    if (pointer && bar_->BoundsInCanvas().Contains(*pointer))
    {
        const auto mark = std::ranges::find_if(marks_, [&pointer](const Mark &candidate) {
            return candidate.node->IsVisible() && candidate.node->BoundsInCanvas().Contains(*pointer);
        });
        if (mark != marks_.end())
            pointed = static_cast<std::size_t>(mark - marks_.begin());
    }
    if (!pointed)
        hints.Set(*hintArea_, {});
    if (!pointed || pointed == hinted_)
    {
        hinted_ = pointed;
        return;
    }
    hinted_ = pointed;
    const Mark &mark = marks_[*pointed];
    const Rect place = mark.node->Bounds();
    hintArea_->SetBounds({place.x, 0, place.width, bar_->NodeSize().height});
    hints.SetLine(*hintArea_, mark.hint);
}

void ReplayMarks::Clear() noexcept
{
    hinted_.reset();
    marks_.clear();
    hintArea_.Reset();
    bar_.Reset();
}

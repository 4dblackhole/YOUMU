#include "Presentation/ToastStack.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiColors.h"
#include "Presentation/VolumeOverlay.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

using namespace PhantomCore;

namespace
{
    // Above the F7 band (1000) and the volume meters (1001).
    constexpr std::uint32_t CanvasOrder = 1002;
    // 1280x720 canvas units. A toast's parts are placed from its bottom-left, Y up.
    constexpr float Width = 320, Height = 64, Gap = 8, Corner = 6, Band = 4;
    constexpr float IconSize = 20, IconLeft = 16, TextLeft = 48, TextRight = 12;
    constexpr float TitleSize = 14, TitleHeight = 18, TitleTop = 10, MessageSize = 12, MessageBottom = 8;
    constexpr float MessageHeight = Height - TitleTop - TitleHeight - MessageBottom;
    constexpr float TextWidth = Width - TextLeft - TextRight;
    constexpr std::uint16_t TitleWeight = 800, MessageWeight = 500;
    // A long message keeps this many lines and ends in an ellipsis.
    constexpr std::size_t MessageLines = 2;
    // The volume meters' top, with the gap a toast keeps to its neighbour.
    constexpr float VolumeLift = VolumeOverlay::CornerTop - VolumeOverlay::CornerBottom + Gap;

    [[nodiscard]] Color ToneColour(const ToastTone tone) noexcept
    {
        if (tone == ToastTone::Success)
            return ui_colors::theme::Brand;
        return tone == ToastTone::Warning ? ui_colors::theme::Sun : ui_colors::theme::Danger;
    }
    [[nodiscard]] Color IconColour(const ToastTone tone) noexcept
    {
        return tone == ToastTone::Warning ? ui_colors::theme::SunOnPlate : ToneColour(tone);
    }
    [[nodiscard]] const char *IconKey(const ToastTone tone) noexcept
    {
        return tone == ToastTone::Success ? "Icons.check" : "Icons.alert";
    }
    using ui_colors::Faded;
    template <typename Component> Component &Require(Visual2DNode &node)
    {
        auto *component = node.GetComponent<Component>();
        if (component == nullptr)
            throw std::logic_error("A toast node is missing a required component."); // style-allow(throw): a toast builds its own nodes; a missing part is a programming error.
        return *component;
    }
    void PaintSprite(Visual2DNode &node, const Color colour)
    {
        VisualStyle style{};
        style.normal = style.hovered = style.pressed = style.disabled = colour;
        Require<SpriteVisualComponent>(node).SetStyle(style);
    }
    // Wrapped to the text width, at most MessageLines lines.
    [[nodiscard]] std::wstring Shorten(const std::wstring &message)
    {
        std::wstring wrapped = WrapText(message, MessageSize, TextWidth);
        std::size_t end = 0;
        for (std::size_t line = 0, from = 0; line < MessageLines; ++line, from = end + 1)
        {
            end = wrapped.find(L'\n', from);
            if (end == std::wstring::npos)
                return wrapped;
        }
        wrapped.resize(end);
        return wrapped + L"…";
    }
} // namespace

void ToastStack::Initialize(ScreenVisual2DManager &visuals, const IWindowSize &window)
{
    visuals_ = visuals;
    window_ = Borrowed<const IWindowSize>(window);
    canvas_ = visuals.CreateOwnedCanvas({{1280, 720}, CanvasScaleMode::FixedHeight, {}, CanvasOrder});
    if (canvas_.Get() == nullptr)
        throw std::runtime_error("Failed to create the toast canvas."); // style-allow(throw): a screen manager that makes no Canvas is broken, as for the other overlays.
    RefreshVisibility();
}

void ToastStack::Shutdown() noexcept
{
    // Each toast still shown ends its borrows and its nodes go (Remove), then the Canvas, then the icon leases, all
    // before the manager that counts them shuts down.
    for (auto &toast : toasts_)
        Remove(toast);
    canvas_.Reset();
    toasts_.clear();
    visuals_.Reset();
    window_.Reset();
    lift_ = 0;
    pressedOnToast_ = pressedElsewhere_ = false;
}

void ToastStack::Show(ToastContent content)
{
    if (canvas_.Get() == nullptr)
        return;
    Toast &toast = toasts_.emplace_back();
    toast.content = std::move(content);
    Build(toast);
    // The oldest toasts that are not leaving yet leave first once more than MaxShown are on screen.
    std::size_t staying = 0;
    for (auto it = toasts_.rbegin(); it != toasts_.rend(); ++it)
    {
        if (it->timeline.Exiting())
            continue;
        if (++staying > MaxShown)
            it->timeline.Dismiss();
    }
    // A leaving toast keeps its slot while it fades, so a fast series would stack above the screen: past MaxSlots the
    // oldest leaving ones go at once.
    for (auto it = toasts_.begin(); toasts_.size() > MaxSlots && it != toasts_.end();)
    {
        if (!it->timeline.Exiting())
        {
            ++it;
            continue;
        }
        Remove(*it);
        it = toasts_.erase(it);
    }
    // The new toast is still the last one (only older ones left above).
    Paint(toasts_.back());
    RefreshVisibility();
}

void ToastStack::Build(Toast &toast)
{
    auto &anchor = canvas_.Get()->AnchorNode(Anchor::BottomRight);
    toast.root = Borrowed<Visual2DNode>(anchor.CreateChild("Toast"));
    toast.plate = Borrowed<Visual2DNode>(CreateSprite(*toast.root, {0, 0, Width, Height}, {}, "Plate"));
    Require<SpriteVisualComponent>(*toast.plate).SetCornerRadius(Corner);
    toast.band = Borrowed<Visual2DNode>(CreateSprite(*toast.root, {0, 0, Band, Height}, {}, "Band"));
    // The skin's white line icon, tinted; without it the toast has no icon rather than a square.
    toast.icon = LeaseSkinImage(*visuals_, *skin_, skin_->Image("Common", IconKey(toast.content.tone)));
    if (toast.icon)
        toast.iconNode = Borrowed<Visual2DNode>(CreateSprite(
            *toast.root, {IconLeft, (Height - IconSize) * 0.5F, IconSize, IconSize}, toast.icon.Get(), "Icon"));
    const auto label = [&](const std::wstring &text, const Rect bounds, const float size, const std::uint16_t weight,
                           const char *const name) -> Visual2DNode &
    {
        auto &node = CreateLabel(*toast.root, bounds, text, name);
        auto &component = Require<TextVisualComponent>(node);
        component.SetFont(fonts_->Text(text));
        component.SetFontSize(size);
        component.SetFontWeight(weight);
        component.SetHorizontalAlignment(TextAlignment::Leading);
        return node;
    };
    toast.title = Borrowed<Visual2DNode>(label(toast.content.title,
                                               {TextLeft, Height - TitleTop - TitleHeight, TextWidth, TitleHeight},
                                               TitleSize, TitleWeight, "Title"));
    toast.message = Borrowed<Visual2DNode>(label(Shorten(toast.content.message),
                                                 {TextLeft, MessageBottom, TextWidth, MessageHeight}, MessageSize,
                                                 MessageWeight, "Message"));
}

void ToastStack::Paint(const Toast &toast) const
{
    const float opacity = toast.timeline.Opacity();
    const float slide = toast.timeline.SlideOut() * (Width + VolumeOverlay::CornerMargin);
    toast.root->SetBounds({-VolumeOverlay::CornerMargin - Width + slide, VolumeOverlay::CornerBottom + lift_ + toast.rise,
                           Width, Height});
    PaintSprite(*toast.plate, Faded(ui_colors::theme::NoticePlate, opacity));
    PaintSprite(*toast.band, Faded(ToneColour(toast.content.tone), opacity));
    if (toast.iconNode != nullptr)
        PaintSprite(*toast.iconNode, Faded(IconColour(toast.content.tone), opacity));
    Require<TextVisualComponent>(*toast.title).SetTextColor(Faded(ui_colors::theme::Ink, opacity));
    Require<TextVisualComponent>(*toast.message).SetTextColor(Faded(ui_colors::theme::InkSoft, opacity));
}

void ToastStack::Remove(Toast &toast) noexcept
{
    // The toast ends its borrows before its nodes go; the icon's image goes after them (the icon node drew it).
    const std::optional<NodeId> root = toast.root ? std::optional(toast.root->Id()) : std::nullopt;
    for (auto *const node : {&toast.root, &toast.plate, &toast.band, &toast.iconNode, &toast.title, &toast.message})
        node->Reset();
    if (root && canvas_.Get() != nullptr)
        static_cast<void>(canvas_.Get()->AnchorNode(Anchor::BottomRight).RemoveChild(*root));
    toast.icon.Reset();
}

std::optional<Point> ToastStack::Pointer(const InputState &input) const
{
    const auto *canvas = canvas_.Get();
    if (canvas == nullptr || window_ == nullptr || !input.IsMouseInsideWindow())
        return std::nullopt;
    const auto size = window_->ClientSize();
    return MapScreenPointer({static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
                            {static_cast<float>(size.width), static_cast<float>(size.height)}, *canvas);
}

std::optional<std::size_t> ToastStack::ToastAt(const std::optional<Point> pointer) const
{
    // Not IsShown: the stack still holds the pointer in the frames hidden for a screenshot, so a click there never
    // reaches the screen behind.
    if (!pointer || canvas_.Get() == nullptr || toasts_.empty())
        return std::nullopt;
    for (std::size_t index = toasts_.size(); index-- > 0;)
    {
        const Toast &toast = toasts_[index];
        if (!toast.timeline.Exiting() && toast.root->BoundsInCanvas().Contains(*pointer))
            return index;
    }
    return std::nullopt;
}

bool ToastStack::ClaimsPointer(const InputState &input) const
{
    if (pressedOnToast_)
        return true;
    // A drag that began on the screen behind stays the screen's.
    return !pressedElsewhere_ && ToastAt(Pointer(input)).has_value();
}

void ToastStack::TrackPress(const InputState &input, const std::optional<std::size_t> hovered)
{
    if (input.WasMouseButtonPressed(MouseButton::Left))
    {
        const bool onToast = hovered.has_value() && !pressedElsewhere_;
        pressedOnToast_ = onToast;
        pressedElsewhere_ = !onToast;
        if (onToast)
        {
            Toast &toast = toasts_[*hovered];
            if (toast.content.folder)
                folders_->Open(*toast.content.folder);
            toast.timeline.Dismiss();
        }
    }
    if (!input.IsMouseButtonDown(MouseButton::Left))
        pressedOnToast_ = pressedElsewhere_ = false;
}

void ToastStack::Update(const InputState &input, const double deltaSeconds, const bool volumeShown)
{
    if (canvas_.Get() == nullptr)
        return;
    const auto hovered = ToastAt(Pointer(input));
    TrackPress(input, hovered);
    lift_ = ApproachEaseOut(lift_, volumeShown ? VolumeLift : 0.0F, deltaSeconds);
    // The newest is at the bottom (slot 0); a leaving toast keeps its slot until it is gone.
    float slot = 0;
    for (std::size_t index = toasts_.size(); index-- > 0;)
    {
        Toast &toast = toasts_[index];
        toast.timeline.Advance(deltaSeconds, hovered == index);
        toast.rise = ApproachEaseOut(toast.rise, slot, deltaSeconds);
        slot += Height + Gap;
    }
    for (auto &toast : toasts_)
        if (toast.timeline.Finished())
            Remove(toast);
    std::erase_if(toasts_, [](const Toast &toast) { return toast.root == nullptr; });
    for (const auto &toast : toasts_)
        Paint(toast);
    RefreshVisibility();
}

void ToastStack::SetHiddenForCapture(const bool hidden) noexcept
{
    hiddenForCapture_ = hidden;
    RefreshVisibility();
}

bool ToastStack::IsShown() const noexcept
{
    return canvas_.Get() != nullptr && !toasts_.empty() && !hiddenForCapture_;
}

const Visual2DNode *ToastStack::ToastNode(const std::size_t index) const noexcept
{
    return index < toasts_.size() ? toasts_[index].root.Get() : nullptr;
}

void ToastStack::RefreshVisibility() noexcept
{
    static_cast<void>(canvas_.SetVisible(IsShown()));
}

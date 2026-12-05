#pragma once
// Only UiDropdown uses this until Y4 removes both; new code uses the engine ScrollView and Scrollbar (ui_kit).

#include "PhantomCore.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

// The drop-down list's scrollbar (UI-02 common part): a 12px grab strip holding a flat
// 6px cobalt bar over a faint rail, with no arrows and no rounded ends. The bar darkens while the
// pointer rests on it and turns solid cobalt while held. A horizontal scrollbar is 8px with a
// 4px bar. Pressing the bar keeps the grab point; pressing the rail brings the bar's centre under
// the pointer and keeps following it. The host owns the scroll offset: it reports the range,
// follows the drag once per frame and applies the offset it gets back.
class UiScrollbar final
{
  public:
    enum class Axis : std::uint8_t
    {
        Vertical,
        Horizontal,
    };
    // Who receives the strip's pointer events: the strip itself (hosts that call Track every frame), or the
    // host's own handler on RailNode, which passes each one to FollowPointerEvent (a drop-down list).
    enum class Events : std::uint8_t
    {
        Own,
        FromHost,
    };
    // What one pointer event on an event-following strip asks of its host: a new offset while dragging, and the
    // wheel turn it received (0 for none).
    struct PointerResult
    {
        std::optional<float> offset;
        float wheel{};
    };
    static constexpr float GrabWidth = 12, HorizontalGrabWidth = 8, MinimumThumb = 32;
    static constexpr PhantomCore::Color Rail = {0.122F, 0.298F, 0.6F, 0.07F};
    static constexpr PhantomCore::Color Thumb = {0.122F, 0.298F, 0.6F, 0.42F};
    static constexpr PhantomCore::Color ThumbHovered = {0.122F, 0.298F, 0.6F, 0.62F};
    static constexpr PhantomCore::Color ThumbHeld = {0.122F, 0.298F, 0.6F, 1.0F};

    UiScrollbar() = default;
    // Nodes may outlive the scrollbar (a drop-down list stays on the Canvas root); they stop calling it.
    ~UiScrollbar();
    UiScrollbar(const UiScrollbar &) = delete;
    UiScrollbar &operator=(const UiScrollbar &) = delete;

    // Creates the strip under parent. The parent's tree owns the nodes.
    void Attach(PhantomCore::Visual2DNode &parent, std::string name, Axis axis = Axis::Vertical,
                Events events = Events::Own);
    // Forgets the nodes when the host removes or rebuilds its tree.
    void Detach() noexcept;
    void SetZIndex(std::int32_t zIndex) noexcept;
    // The grab strip in the parent's (Y-up) coordinates; its thickness may be scaled.
    void SetRail(PhantomCore::Rect rail);
    // Lengths along the axis. Offset zero is the top (left) end. Nothing to scroll hides the strip.
    void SetRange(float viewport, float content, float offset);
    // Follows a drag that started on the strip. Call once per frame after the input router with the
    // pointer in Canvas coordinates; returns the offset the drag asks for.
    [[nodiscard]] std::optional<float> Track(std::optional<PhantomCore::Point> canvasPointer, bool leftButtonDown);
    // For a host without a per-frame pointer (a drop-down list, attached with Events::FromHost): the host's handler
    // on RailNode passes every pointer event here with `apply`, which gets the result before the bar is painted for
    // the event. `apply` is only called, never kept, so a host can own the strip without a reference cycle.
    template <typename Apply> void FollowPointerEvent(const PhantomCore::PointerEvent &event, Apply &&apply)
    {
        if (rail_ == nullptr)
            return;
        apply(Follow(event));
        Paint(event.Type() != PhantomCore::PointerEventType::Leave && OnThumb(event.canvasPosition));
    }
    // Ends a drag without moving, e.g. when the host closes.
    void Release() noexcept;

    [[nodiscard]] bool IsDragging() const noexcept { return dragging_; }
    [[nodiscard]] bool IsShown() const noexcept;
    [[nodiscard]] PhantomCore::Visual2DNode *RailNode() const noexcept { return rail_; }
    [[nodiscard]] PhantomCore::Visual2DNode *ThumbNode() const noexcept { return thumb_; }

  private:
    void BeginDrag(PhantomCore::Point canvasPointer);
    void OnPointer(const PhantomCore::PointerEvent &event);
    // The drag and wheel of one event for FollowPointerEvent.
    [[nodiscard]] PointerResult Follow(const PhantomCore::PointerEvent &event);
    [[nodiscard]] bool OnThumb(PhantomCore::Point canvasPointer) const;
    [[nodiscard]] float DragOffset(PhantomCore::Point canvasPointer);
    void Layout();
    void Paint(bool hovered) noexcept;
    [[nodiscard]] float Along(PhantomCore::Point canvasPointer) const;
    [[nodiscard]] float ThumbStart() const noexcept;
    [[nodiscard]] float Travel() const noexcept;

    PhantomCore::Visual2DNode *rail_{}, *track_{}, *thumb_{};
    // The rail's own pointer handler (Events::Own) reaches the scrollbar through this; cleared when it goes.
    std::shared_ptr<UiScrollbar *> self_;
    Axis axis_{Axis::Vertical};
    PhantomCore::Rect bounds_{};
    float viewport_{}, content_{}, offset_{}, thumbLength_{};
    // Distance from the bar's leading edge to the pointer while dragging.
    float grab_{};
    bool dragging_{};
    enum class PaintState : std::uint8_t
    {
        Resting,
        Pointed,
        Held,
    };
    // The thumb colour last painted; empty until the first paint after Attach or Detach.
    std::optional<PaintState> painted_;
};

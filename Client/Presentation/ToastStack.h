#pragma once

#include "App/FolderOpener.h"
#include "App/SkinSetSelection.h"
#include "PhantomCore.h"
#include "Presentation/ToastMotion.h"
#include "Presentation/UiFonts.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// What one corner toast says.
struct ToastContent
{
    ToastTone tone{};
    std::wstring title;
    std::wstring message;
    // Opened when the toast is clicked (the click also dismisses it); none: a click only dismisses it.
    std::optional<std::filesystem::path> folder;
};

// osu!-style notifications in the bottom-right corner, above every screen on their own Canvas (like VolumeOverlay):
// a light plate with a tone band, the skin's icon, a title and a message. The newest is at the bottom and pushes the
// others up (ToastMotion); at most MaxShown stay, the oldest leaving first. While the volume meters show, the stack
// rises above them. A click opens the toast's folder and dismisses it; the pointer on a toast pauses its hold and is
// claimed from the screens behind (ClaimsPointer). The game client (YOUMUGame) owns one as a value member.
class ToastStack final
{
  public:
    static constexpr std::size_t MaxShown = 5;
    // Slots on screen, leaving toasts included: MaxShown and one fading out above them. Six slots and the rise over
    // the volume meters stay within a 720 high screen.
    static constexpr std::size_t MaxSlots = MaxShown + 1;

    // fonts, skin, folders: the game client's, members declared before this stack, so they outlive it.
    ToastStack(const UiFonts &fonts, const SkinSetSelection &skin, IFolderOpener &folders) noexcept
        : fonts_(fonts), skin_(skin), folders_(folders)
    {
    }
    // A stack destroyed without Shutdown (an early exit) ends its toasts' borrows in the same order.
    ~ToastStack() { Shutdown(); }
    ToastStack(const ToastStack &) = delete;
    ToastStack &operator=(const ToastStack &) = delete;

    // visuals and window are the engine's, which outlive the stack's run (Shutdown comes first).
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, const PhantomCore::IWindowSize &window);
    void Shutdown() noexcept;
    void Show(ToastContent content);
    // Before the screens update: whether the pointer is the stack's this Update (on a toast, or pressed on one).
    [[nodiscard]] bool ClaimsPointer(const PhantomCore::InputState &input) const;
    // After the screens: clicks, hover, motion. volumeShown lifts the stack above the volume meters.
    void Update(const PhantomCore::InputState &input, double deltaSeconds, bool volumeShown);
    // Hides the stack in the frame a screenshot is taken of; it shows again in the next one.
    void SetHiddenForCapture(bool hidden) noexcept;
    // Toasts on screen, leaving ones included, and whether the stack's Canvas is shown (tests).
    [[nodiscard]] std::size_t Count() const noexcept { return toasts_.size(); }
    [[nodiscard]] bool IsShown() const noexcept;
    // The toast at index (oldest first) for tests: its root node, or null.
    [[nodiscard]] const PhantomCore::Visual2DNode *ToastNode(std::size_t index) const noexcept;

  private:
    struct Toast
    {
        ToastContent content;
        ToastTimeline timeline;
        // The toast's place above the stack's bottom, moving toward its slot.
        float rise{};
        // The icon's image; the icon node draws it until the toast leaves.
        PhantomCore::ImageLease icon;
        // Nodes of the stack's Canvas, which owns them; root is removed when the toast leaves, after these end.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> root, plate, band, iconNode, title, message;
    };

    void Build(Toast &toast);
    void Paint(const Toast &toast) const;
    void Remove(Toast &toast) noexcept;
    [[nodiscard]] std::optional<PhantomCore::Point> Pointer(const PhantomCore::InputState &input) const;
    // The index of the toast under the pointer that is not leaving.
    [[nodiscard]] std::optional<std::size_t> ToastAt(std::optional<PhantomCore::Point> pointer) const;
    void TrackPress(const PhantomCore::InputState &input, std::optional<std::size_t> hovered);
    void RefreshVisibility() noexcept;

    PhantomCore::Borrowed<const UiFonts> fonts_;
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<IFolderOpener> folders_;
    // The engine's, borrowed from Initialize to Shutdown.
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const PhantomCore::IWindowSize> window_; // the same.
    // Oldest first. Each toast's icon ImageLease ends after the node that draws it (Remove, Visual2DGuide); Shutdown
    // removes every toast before the Canvas goes.
    std::vector<Toast> toasts_;
    PhantomCore::ScreenCanvasHandle canvas_;
    float lift_{};
    bool pressedOnToast_{};
    bool pressedElsewhere_{};
    bool hiddenForCapture_{};

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

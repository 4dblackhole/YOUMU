#pragma once
#include "../EditorAction.h"
#include "PhantomCore.h"
#include <optional>
#include <string>
#include <string_view>

// One page of the editor under the tab bar. EditorView keeps one per EditorTab, draws the current
// one into each build and hands it the input the shared shell (menu, footer, modals) leaves.
class IEditorTab
{
  public:
    virtual ~IEditorTab() = default;
    // Text key of the tab bar caption.
    [[nodiscard]] virtual std::string_view CaptionKey() const noexcept = 0;
    // Retained nodes under the editor node, made once before the first build.
    virtual void Initialize(PhantomCore::Visual2DNode &editorNode) { static_cast<void>(editorNode); }
    virtual void Shutdown() noexcept {}
    // The frame was laid out again (window size).
    virtual void Resize() {}
    // At the start of each build: whether this tab is the current one.
    virtual void Show(bool current) { static_cast<void>(current); }
    // Draws the tab body for one build. Only the current tab draws.
    virtual void Build() = 0;
    // Every frame after the build, for the current tab: what moves on its own (Compose's Preview).
    virtual void Advance(double deltaSeconds) { static_cast<void>(deltaSeconds); }
    // A build failed: hide retained nodes until the next successful build.
    virtual void BuildFailed() noexcept {}
    // After the body is drawn: whether the tab's input nodes take the pointer.
    virtual void SyncInput(bool usable) { static_cast<void>(usable); }
    // Keys after the shared shortcuts, without Ctrl or Alt, while no field types and no modal is open.
    virtual void UpdateKeys(const PhantomCore::InputState &input) { static_cast<void>(input); }
    // The same with Alt held (and not Ctrl).
    virtual void UpdateAltKeys(const PhantomCore::InputState &input) { static_cast<void>(input); }
    // Escape: ends a gesture of the tab's own under way (a drag) and says so; otherwise Escape goes on as usual.
    [[nodiscard]] virtual bool CancelGesture() noexcept { return false; }
    // Whether a right press at point is the tab's even over one of its controls (an effect row's head).
    [[nodiscard]] virtual bool TakesRightPress(PhantomCore::Point point) const
    {
        static_cast<void>(point);
        return false;
    }
    // Keys that act on the field being typed in, besides the text it takes itself.
    virtual void UpdateTypingKeys(const PhantomCore::InputState &input) { static_cast<void>(input); }
    // One wheel step (+1 later) over the frame; the shell rebuilds afterwards.
    virtual void Wheel(int direction, std::optional<PhantomCore::Point> point, bool control)
    {
        static_cast<void>(direction);
        static_cast<void>(point);
        static_cast<void>(control);
    }
    // The pointer before shared controls take a press; true when the tab used it (a drag, a right click).
    virtual bool UpdatePointer(const PhantomCore::InputState &input, PhantomCore::Point point)
    {
        static_cast<void>(input);
        static_cast<void>(point);
        return false;
    }
    // The same while the pointer is outside the window: a drag that began in the tab still sees its release.
    virtual void UpdatePointerAway(const PhantomCore::InputState &input) { static_cast<void>(input); }
    // The tab's engine controls (a form): an action of one of its nodes runs it (true) and says why a field's
    // commit refused; Update commits a field the focus left; Editing while one is typed in; Contains for a node of
    // the tab's controls, which take the pointer from the tab's drawn areas below.
    struct Answer
    {
        bool handled{};
        std::optional<EditorMessage> refused;
    };
    [[nodiscard]] virtual Answer Handle(const PhantomCore::Action &action, const EditorActionContext &context)
    {
        static_cast<void>(action);
        static_cast<void>(context);
        return {};
    }
    [[nodiscard]] virtual std::optional<EditorMessage> UpdateFields(const EditorActionContext &context)
    {
        static_cast<void>(context);
        return std::nullopt;
    }
    [[nodiscard]] virtual bool Editing() const { return false; }
    [[nodiscard]] virtual bool Contains(const PhantomCore::Visual2DNode &node) const noexcept
    {
        static_cast<void>(node);
        return false;
    }
    // The action of a press area the tab drew on a surface of its own, over the view's.
    [[nodiscard]] virtual std::optional<EditorAction> ActionAt(PhantomCore::Point point) const
    {
        static_cast<void>(point);
        return std::nullopt;
    }
    // A left press that no shared control took.
    virtual void Press(const PhantomCore::InputState &input, PhantomCore::Point point, bool doubleClick)
    {
        static_cast<void>(input);
        static_cast<void>(point);
        static_cast<void>(doubleClick);
    }
};

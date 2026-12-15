#pragma once
#include "../EditorSurface.h"
#include "PhantomCore.h"
#include <cstdint>

// Compose's Preview: the play screen's 1280x720 scaled down into a 16:9 picture that cuts off what lies outside it,
// with dark bands beside it. What stands under Screen() is placed as on the play screen; the picture's size is the
// pane's.
class EditorPreviewPane final
{
  public:
    static constexpr PhantomCore::Size ScreenSize{1280, 720};

    EditorPreviewPane(const SkinSetSelection &skin, const UiFonts &fonts) noexcept : surface_(skin, fonts) {}
    EditorPreviewPane(const EditorPreviewPane &) = delete;
    EditorPreviewPane &operator=(const EditorPreviewPane &) = delete;

    // parent: a node of the editor's Canvas, which outlives the pane's use of it (Shutdown before the Canvas goes); z:
    // the pane's layer among parent's children.
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, PhantomCore::Visual2DNode &parent, std::int32_t z);
    void Shutdown() noexcept;
    // column and picture in parent's coordinates; pixelScale: device pixels of one of parent's units.
    void Place(PhantomCore::Rect column, PhantomCore::Rect picture, float pixelScale);
    void SetVisible(bool visible);
    // The play screen's space; its origin is the screen's centre, like the play screen's own Canvas.
    [[nodiscard]] PhantomCore::Visual2DNode &Screen() const noexcept { return *screen_; }
    // What is drawn in that space, under the nodes of Screen().
    [[nodiscard]] EditorSurface &Surface() noexcept { return surface_; }

  private:
    // On the Canvas: the column's dark fill, the picture that clips and the scaled screen in it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> column_, picture_, screen_;
    EditorSurface surface_; // On screen_.
};

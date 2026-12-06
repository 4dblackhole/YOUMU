#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include <filesystem>
#include <vector>

class SongBackgroundPreview final
{
  public:
    // Chart backgrounds stay registered while they are among the last RecentBackgrounds shown here; older ones
    // are released, so browsing many songs keeps a bounded number of textures (graphics memory, and the engine's
    // texture descriptor heap that every screen shares).
    static constexpr std::size_t RecentBackgrounds = 64;

    // skin: the game client's selection, which outlives every Scene and the views they own.
    SongBackgroundPreview(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin)
        : visuals_(visuals), skin_(skin)
    {
        recent_.reserve(RecentBackgrounds + 1);
    }
    // The renderer decodes chart backgrounds on its worker. It is the engine's, which outlives every Scene view.
    void Initialize(PhantomCore::Visual2DRenderSystem &rendering) noexcept { rendering_ = &rendering; }
    void CreateBackground(PhantomCore::Visual2DNode &board);
    // The jacket frame is a skinned sprite; the square-cropped chart BG sits inside it.
    void BindPreview(PhantomCore::Visual2DNode &frame, PhantomCore::Visual2DNode &image);
    // The screen pixels the background covers. The one picture serves the background and, drawn smaller through
    // its mip levels, the jacket: it is read for the screen, and Update reads it again only when a larger screen
    // needs a larger size step (a picture set after this, in the same frame, is read for it at once).
    void SetScreen(PhantomCore::ImageFit screen) noexcept;
    // Starts showing a chart background; Update shows it once it is decoded (at once without a renderer).
    void SetImage(const std::filesystem::path &path, PhantomCore::Size viewport, double offsetX = 0, double offsetY = 0);
    void Update();
    void LayoutBackground(PhantomCore::Size viewport);
    // bounds: the picture square in its parent's coordinates.
    void LayoutPreview(PhantomCore::Rect bounds);
    void Reset() noexcept;

  private:
    struct Shown
    {
        std::filesystem::path path;
        PhantomCore::ImageHandle image;
    };
    void LayoutImage();
    void Show();
    // Decodes the shown picture again for screenFit_, keeping it on screen until the new one is ready.
    void Reload();
    // Forgets a picture still being decoded for the previous selection.
    void DropPending() noexcept;
    void Remember(const std::filesystem::path &path, PhantomCore::ImageHandle image);

    PhantomCore::ScreenVisual2DManager &visuals_;
    const SkinSetSelection &skin_; // The game client's; it outlives the preview (see the constructor).
    // The picture shown or being decoded, the screen it is read for, and the board it is laid out in (the latest
    // one, also for a picture still decoding).
    PhantomCore::ImageRequest previewRequest_;
    PhantomCore::ImageHandle previewHandle_;
    PhantomCore::ImageFit screenFit_{};
    PhantomCore::Size viewport_{};
    // Oldest first; the last one is on screen. One picture per path: one read for another screen replaces it.
    std::vector<Shown> recent_;
    PhantomCore::Size previewImageSize_{};
    PhantomCore::Point chartBackgroundOffset_{};
    // Nodes of MusicSelectView's Canvas, which owns them; it calls Reset before releasing that Canvas.
    PhantomCore::Visual2DNode *chartBackground_{};
    PhantomCore::Visual2DNode *preview_{};
    PhantomCore::Visual2DNode *previewImage_{};
    PhantomCore::Visual2DRenderSystem *rendering_{};
    // Whether previewRequest_ is being decoded, to be shown once ready.
    bool pending_{};
};

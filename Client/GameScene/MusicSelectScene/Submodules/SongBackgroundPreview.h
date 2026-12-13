#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "ChartBackgroundCrossfade.h"
#include "Presentation/ScreenImageRead.h"
#include <filesystem>
#include <optional>
#include <vector>

class SongBackgroundPreview final
{
  public:
    // Chart backgrounds stay leased while they are among the last RecentBackgrounds shown here; older leases end,
    // so browsing many songs keeps a bounded number of textures (graphics memory, and the engine's texture
    // descriptor heap that every screen shares). Another screen leasing the same picture keeps it alive, as do the
    // full-screen layers for the at most three pictures they draw or wait to draw.
    static constexpr std::size_t RecentBackgrounds = 64;

    // skin: the game client's selection, which outlives every Scene and the views they own.
    SongBackgroundPreview(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin)
        : visuals_(visuals), skin_(skin)
    {
        recent_.reserve(RecentBackgrounds + 1);
    }
    // The renderer decodes chart backgrounds on its worker. It is the engine's, which outlives every Scene view.
    void Initialize(PhantomCore::Visual2DRenderSystem &rendering) noexcept { read_.Initialize(rendering); }
    void CreateBackground(PhantomCore::Visual2DNode &board);
    // The jacket frame is a skinned sprite; the square-cropped chart BG sits inside it.
    void BindPreview(PhantomCore::Visual2DNode &frame, PhantomCore::Visual2DNode &image);
    // The screen pixels the background covers. The one picture serves the background and, drawn smaller through
    // its mip levels, the jacket: it is read for the screen, and Update reads it again only when a larger screen
    // needs a larger size step (a picture set after this, in the same frame, is read for it at once).
    void SetScreen(PhantomCore::ImageFit screen) noexcept { read_.SetScreen(screen); }
    // Starts showing a chart background; Update fades it in once it is decoded (at once without a renderer), as
    // ChartBackgroundCrossfade describes. The shown one stays until then. No path, or a picture that cannot be
    // read, fades to the skin background. Every picture is centred: song select does not apply the chart's authored
    // offset (the loading, play and result screens do).
    void SetImage(const std::optional<std::filesystem::path> &path, PhantomCore::Size viewport);
    // Polls the read, then advances the fades by deltaSeconds.
    void Update(double deltaSeconds);
    void LayoutBackground(PhantomCore::Size viewport);
    // bounds: the picture square in its parent's coordinates.
    void LayoutPreview(PhantomCore::Rect bounds);
    void Reset() noexcept;

  private:
    struct Shown
    {
        std::filesystem::path path;
        PhantomCore::ImageLease image;
    };
    void LayoutImage();
    void Show();
    // A read that did not give a picture: the selected chart has no chart BG to fade to.
    void Fail();
    // Sets the full-screen sprites from the fade and lays them out.
    void Apply();
    void Remember(const std::filesystem::path &path, PhantomCore::ImageLease image);

    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    // The game client's; it outlives the preview (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    // The picture shown or being decoded with the screen it is read for, and the board it is laid out in (the
    // latest one, also for a picture still decoding).
    ScreenImageRead read_;
    // The jacket's picture: borrowed from recent_.back(), which leases it while the jacket draws it.
    PhantomCore::ImageHandle previewHandle_;
    PhantomCore::Size viewport_{};
    // Oldest first; the newest is the selected chart's. One picture per path: one read for another screen replaces
    // it. MusicSelectView resets this preview before it releases the Canvas; Reset takes the pictures off the
    // sprites before the leases end.
    std::vector<Shown> recent_;
    std::optional<PhantomCore::Size> previewImageSize_; // None without a picture.
    // The full-screen BG pictures, each with its own lease, and their alphas.
    ChartBackgroundCrossfade fade_;
    // Nodes of MusicSelectView's Canvas, which owns them; it calls Reset before releasing that Canvas.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> chartBackground_;
    // The same; draws the fade's Previous under chartBackground_.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> previousBackground_;
    // The same; black under both layers while they fade over each other.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> chartBackdrop_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> preview_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> previewImage_;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

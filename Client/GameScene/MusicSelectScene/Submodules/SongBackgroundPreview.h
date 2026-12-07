#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/ScreenImageRead.h"
#include <filesystem>
#include <optional>
#include <vector>

class SongBackgroundPreview final
{
  public:
    // Chart backgrounds stay leased while they are among the last RecentBackgrounds shown here; older leases end,
    // so browsing many songs keeps a bounded number of textures (graphics memory, and the engine's texture
    // descriptor heap that every screen shares). Another screen leasing the same picture keeps it alive.
    static constexpr std::size_t RecentBackgrounds = 64;
    // Seconds each step of a chart BG change takes: the decoded picture fading in over the shown one; then, where the
    // new one leaves the board uncovered, the old one fading out (or the black backdrop fading in or out, to or from
    // no chart BG). A step nothing can be seen through is done at once.
    static constexpr double FadeSeconds = 0.5;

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
    // Starts showing a chart background; Update fades it in once it is decoded (at once without a renderer). The shown
    // one stays until then. An empty path, or a picture that cannot be read, fades to the skin background.
    void SetImage(const std::filesystem::path &path, PhantomCore::Size viewport, double offsetX = 0, double offsetY = 0);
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
    // A decoded chart BG as one full-screen sprite draws it. recent_ leases the image.
    struct Picture
    {
        std::filesystem::path path;
        PhantomCore::ImageHandle image;
        PhantomCore::Size size{};
        PhantomCore::Point offset{};
    };
    // A full-screen sprite: the picture it draws and how far it is faded in (0 to 1).
    struct Layer
    {
        std::optional<Picture> picture;
        float alpha{};
    };
    void LayoutImage();
    void Show();
    // A read that did not give a picture: the selected chart has no chart BG to fade to.
    void Fail();
    // Shows a decoded picture of the selected chart: at once on the layer that already draws it, otherwise next.
    void ShowPicture(Picture picture);
    // Puts the waiting picture on top once a layer is free; true when it did.
    bool StartNext();
    // Advances the fades by step (a share of FadeSeconds); true when an alpha changed.
    bool Advance(float step);
    // Lets go of the pictures that have faded out; true when it let go of one.
    bool DropFadedOut() noexcept;
    // Sets the sprites from the layers and lays them out.
    void Apply();
    [[nodiscard]] bool Drawn(const std::filesystem::path &path) const noexcept;
    void Remember(const std::filesystem::path &path, PhantomCore::ImageLease image);

    PhantomCore::ScreenVisual2DManager &visuals_;
    const SkinSetSelection &skin_; // The game client's; it outlives the preview (see the constructor).
    // The picture shown or being decoded with the screen it is read for, and the board it is laid out in (the
    // latest one, also for a picture still decoding).
    ScreenImageRead read_;
    // The jacket's picture: borrowed from recent_.back(), which leases it while the jacket draws it.
    PhantomCore::ImageHandle previewHandle_;
    PhantomCore::Size viewport_{};
    // Oldest first; the newest is the selected chart's. One picture per path: one read for another screen replaces
    // it. A picture a layer draws or next_ holds never leaves (see Remember). MusicSelectView resets this preview
    // before it releases the Canvas; Reset takes the pictures off the sprites before the leases end.
    std::vector<Shown> recent_;
    PhantomCore::Size previewImageSize_{};
    PhantomCore::Point chartBackgroundOffset_{};
    // The top layer: the selected chart's BG, or the last one while the selected one is read or fades away.
    Layer current_;
    // Under current_: the BG it fades in over, which fades out after it.
    Layer previous_;
    // A decoded BG of the selected chart waiting for previous_ to be free; only the newest waits.
    std::optional<Picture> next_;
    // How far the black backdrop under both layers is faded in.
    float backdropAlpha_{};
    // Whether current_ is the selected chart's BG (it fades in) or one the selection left (it fades out).
    bool showCurrent_{};
    // Nodes of MusicSelectView's Canvas, which owns them; it calls Reset before releasing that Canvas.
    PhantomCore::Visual2DNode *chartBackground_{};
    PhantomCore::Visual2DNode *previousBackground_{}; // The same; draws previous_ under chartBackground_.
    PhantomCore::Visual2DNode *chartBackdrop_{}; // The same; black under both where an offset moves a picture.
    PhantomCore::Visual2DNode *preview_{};
    PhantomCore::Visual2DNode *previewImage_{};
};

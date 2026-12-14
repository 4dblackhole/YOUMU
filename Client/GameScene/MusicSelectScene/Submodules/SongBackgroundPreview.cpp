#include "SongBackgroundPreview.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/UiColors.h"
#include "SongSelectLayout.h"
#include <algorithm>
#include <variant>

using namespace PhantomCore;

using namespace song_select;

void SongBackgroundPreview::CreateBackground(Visual2DNode &board)
{
    // Bottom to top: black under the fading pictures, the BG fading out, the selected chart's BG. Without a chart BG
    // the skin background under them shows.
    chartBackdrop_ = CreateChartBackdrop(board, "SongBackdrop");
    previousBackground_ = CreateSprite(board, {}, {}, "SongBackground.Previous");
    chartBackground_ = CreateSprite(board, {}, {}, "SongBackground");
    Apply();
}

void SongBackgroundPreview::BindPreview(Visual2DNode &frame, Visual2DNode &image)
{
    preview_ = frame;
    previewImage_ = image;
    BindSkinImage(frame, *visuals_, *skin_, "MusicSelect", "Detail.JacketEmpty");
}

void SongBackgroundPreview::SetImage(const std::optional<std::filesystem::path> &path, Size viewport)
{
    viewport_ = viewport;
    // The same picture stays as it is shown or read; its layers are laid out for the viewport given.
    const auto &request = read_.Request();
    const bool same = request ? path == request->path : !path;
    if (same)
    {
        Apply();
        return;
    }
    // A picture still being decoded, or waiting to fade in, for the previous selection is dropped as the path
    // changes. The shown BG stays until the new one is decoded.
    if (path)
        read_.Start(*path);
    else
        read_.Clear();
    fade_.DropNext();
    previewHandle_ = {};
    previewImageSize_.reset();
    previewImage_->SetVisible(false);
    RequireComponent<SpriteVisualComponent>(*previewImage_).SetImage({});
    BindSkinImage(*preview_, *visuals_, *skin_, "MusicSelect", "Detail.JacketEmpty");
    if (!path)
    {
        Fail();
        return;
    }
    // The picture is decoded on the engine's worker (a large PNG no longer stops song select); Update shows it.
    Update(0);
}

void SongBackgroundPreview::Update(const double deltaSeconds)
{
    const auto outcome = read_.Update();
    if (outcome.ready)
        Show();
    else if (outcome.failure)
        Fail();
    const bool covers = chartBackground_ != nullptr && ChartBackgroundCovers(*chartBackdrop_, *chartBackground_);
    if (fade_.Advance(deltaSeconds, covers))
        Apply();
}

void SongBackgroundPreview::Show()
{
    try
    {
        const ImageRequest &request = read_.Request().value(); // Update reported it ready.
        auto leased = visuals_->TryLeaseImage(request.path, request.fit);
        auto *const found = std::get_if<ImageLease>(&leased);
        // Artwork that does not load keeps the empty jacket, like the failures caught below.
        if (found == nullptr)
        {
            Fail();
            return;
        }
        const ImageHandle image = found->Get();
        const auto size = DrawableImageSize(*visuals_, image);
        // The full-screen layer's own lease: the picture is registered now, so this only counts it once more.
        auto layerLeased = visuals_->TryLeaseImage(request.path, request.fit);
        auto *const layerLease = std::get_if<ImageLease>(&layerLeased);
        if (!size || layerLease == nullptr)
        {
            Fail();
            return;
        }
        const std::filesystem::path path = request.path;
        Remember(path, std::move(*found));
        // The jacket borrows recent_'s lease, whose older read of the path Remember may have just ended: it changes
        // before anything here can throw. The layers hold their own leases.
        previewHandle_ = image;
        previewImageSize_ = *size;
        auto &sprite = RequireComponent<SpriteVisualComponent>(*previewImage_);
        sprite.SetImage(image);
        sprite.SetTint(PureWhite);
        fade_.Show({path, std::move(*layerLease), *size});
        Apply();
        LayoutImage();
        previewImage_->SetVisible(true);
        BindSkinImage(*preview_, *visuals_, *skin_, "MusicSelect", "Detail.Jacket");
    }
    catch (const std::exception &)
    {
        // Missing/corrupt artwork keeps the empty jacket until the selected path changes.
        Fail();
    }
}

void SongBackgroundPreview::Fail()
{
    // A larger read of the shown picture that fails keeps it, as ScreenImageRead keeps what the caller shows.
    const auto &request = read_.Request();
    if (request && fade_.Holds(request->path))
        return;
    fade_.Hide();
    Apply();
}

void SongBackgroundPreview::Apply()
{
    if (chartBackground_ == nullptr)
        return;
    const auto draw = [](Visual2DNode &node, const ChartBackgroundCrossfade::Layer &layer) {
        auto &sprite = RequireComponent<SpriteVisualComponent>(node);
        sprite.SetImage(layer.picture ? layer.picture->image.Get() : ImageHandle{});
        sprite.SetTint(ui_colors::Faded(PureWhite, layer.alpha));
        node.SetVisible(layer.picture.has_value());
    };
    draw(*previousBackground_, fade_.Previous());
    draw(*chartBackground_, fade_.Current());
    RequireComponent<SpriteVisualComponent>(*chartBackdrop_).SetTint(ui_colors::Faded(ChartBackgroundEdge, fade_.Backdrop()));
    chartBackdrop_->SetVisible(fade_.Backdrop() > 0);
    LayoutBackground(viewport_);
}

void SongBackgroundPreview::Remember(const std::filesystem::path &path, ImageLease image)
{
    // The new lease is taken before the path's older one (a read for a smaller screen) ends, so a picture both
    // name stays.
    std::erase_if(recent_, [&path](const Shown &shown) { return shown.path == path; });
    recent_.push_back({path, std::move(image)});
    // The newest is the selected chart's and never leaves.
    while (recent_.size() > RecentBackgrounds)
        recent_.erase(recent_.begin());
}

void SongBackgroundPreview::LayoutBackground(Size viewport)
{
    viewport_ = viewport;
    if (!chartBackground_) return;
    // The board places its children from its lower-left corner, so its centre is half its size in.
    const ChartBackgroundScreen screen{viewport, {viewport.width / 2, viewport.height / 2}};
    const auto layout = [&](Visual2DNode &node, const ChartBackgroundCrossfade::Layer &layer) {
        const ChartBackgroundPicture *const picture = layer.picture ? &*layer.picture : nullptr;
        // Centred: song select does not apply the chart's authored offset.
        LayoutChartBackground(*chartBackdrop_, node, screen,
                              picture ? std::optional<Size>{picture->size} : std::nullopt, Point{});
    };
    layout(*previousBackground_, fade_.Previous());
    layout(*chartBackground_, fade_.Current());
}

void SongBackgroundPreview::LayoutImage()
{
    if (previewImage_ == nullptr)
        return;
    // The frame node is the jacket's square plus the shadow band along its right and bottom. Y is up, so the band is
    // under the square: the cover sits one border in from the square's left and top.
    const Size size{std::max(preview_->NodeSize().width - layout::JacketShadow - layout::JacketBorder * 2, 1.0F),
                    std::max(preview_->NodeSize().height - layout::JacketShadow - layout::JacketBorder * 2, 1.0F)};
    previewImage_->SetBounds({layout::JacketBorder, layout::JacketShadow + layout::JacketBorder, size.width, size.height});
    if (!previewImageSize_)
        return;
    const Size image = *previewImageSize_;
    const auto scale = std::max(size.width / image.width, size.height / image.height);
    const Float2 uvScale{size.width / (image.width * scale), size.height / (image.height * scale)};
    RequireComponent<SpriteVisualComponent>(*previewImage_).SetUvTransform(
        uvScale, {(1 - uvScale.x) * .5F, (1 - uvScale.y) * .5F});
}

void SongBackgroundPreview::LayoutPreview(const Rect bounds)
{
    if (!preview_)
        return;
    preview_->SetBounds({bounds.x, bounds.y - layout::JacketShadow, bounds.width + layout::JacketShadow,
                         bounds.height + layout::JacketShadow});
    LayoutImage();
}

void SongBackgroundPreview::Reset() noexcept
{
    // Song select's Shutdown is the one caller; its Initialize lends the renderer again.
    read_.Release();
    // The sprites let go of the shown pictures before the leases end.
    for (auto *const node : {previewImage_.Get(), chartBackground_.Get(), previousBackground_.Get()})
        if (auto *const sprite = node ? node->GetComponent<SpriteVisualComponent>() : nullptr)
            sprite->SetImage({});
    previewHandle_ = {};
    viewport_ = {};
    fade_.Clear();
    recent_.clear();
    previewImageSize_.reset();
    chartBackdrop_.Reset();
    chartBackground_.Reset();
    previousBackground_.Reset();
    preview_.Reset();
    previewImage_.Reset();
}

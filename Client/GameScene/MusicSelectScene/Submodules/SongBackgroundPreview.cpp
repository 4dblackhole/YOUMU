#include "SongBackgroundPreview.h"
#include "Presentation/BackgroundLayout.h"
#include "SongSelectLayout.h"
#include <variant>

using namespace PhantomCore;

using namespace song_select;

void SongBackgroundPreview::CreateBackground(Visual2DNode &board)
{
    // Black under the chart BG, where its offset leaves the board uncovered; without a chart BG the skin
    // background shows.
    chartBackdrop_ = &CreateChartBackdrop(board, {}, "SongBackdrop");
    chartBackground_ = &CreateSprite(board, {}, {}, "SongBackground");
    ShowBackground(false);
}

void SongBackgroundPreview::ShowBackground(const bool shown)
{
    chartBackdrop_->SetVisible(shown);
    chartBackground_->SetVisible(shown);
}

namespace
{
    // The exported frame is 309px for a 196px picture at 1.5x: 5 logical px of rim per side.
    constexpr float JacketRim = 5.0F;
}

void SongBackgroundPreview::BindPreview(Visual2DNode &frame, Visual2DNode &image)
{
    preview_ = &frame;
    previewImage_ = &image;
    BindSkinImage(frame, visuals_, skin_, "MusicSelect", "Detail.JacketEmpty");
}

void SongBackgroundPreview::SetImage(const std::filesystem::path &path, Size viewport,
                                     double offsetX, double offsetY)
{
    chartBackgroundOffset_ = {static_cast<float>(offsetX), static_cast<float>(offsetY)};
    viewport_ = viewport;
    if (read_.Request().path == path)
    {
        LayoutBackground(viewport);
        return;
    }
    // A picture still being decoded for the previous selection is dropped as the path changes.
    read_.Start(path);
    previewHandle_ = {};
    previewImageSize_ = {};
    previewImage_->SetVisible(false);
    RequireComponent<SpriteVisualComponent>(*previewImage_).SetImage({});
    ShowBackground(false);
    RequireComponent<SpriteVisualComponent>(*chartBackground_).SetImage({});
    BindSkinImage(*preview_, visuals_, skin_, "MusicSelect", "Detail.JacketEmpty");
    if (path.empty())
        return;
    // The picture is decoded on the engine's worker (a large PNG no longer stops song select); Update shows it.
    Update();
}

void SongBackgroundPreview::Update()
{
    // Missing/corrupt artwork keeps the empty jacket until the selected path changes.
    if (read_.Update().ready)
        Show();
}

void SongBackgroundPreview::Show()
{
    try
    {
        auto leased = visuals_.TryLeaseImage(read_.Request().path, read_.Request().fit);
        auto *const found = std::get_if<ImageLease>(&leased);
        // Artwork that does not load keeps the empty jacket, like the failures caught below.
        if (found == nullptr)
            return;
        const ImageHandle image = found->Get();
        const auto size = DrawableImageSize(visuals_, image);
        if (!size)
            return;
        previewHandle_ = image;
        // The sprites are set in this same call, before any frame draws the picture a replaced lease held.
        Remember(read_.Request().path, std::move(*found));
        previewImageSize_ = *size;
        auto &sprite = RequireComponent<SpriteVisualComponent>(*previewImage_);
        sprite.SetImage(image);
        sprite.SetTint(PureWhite);
        auto &background = RequireComponent<SpriteVisualComponent>(*chartBackground_);
        background.SetImage(image);
        background.SetTint(PureWhite);
        // The board's latest size: it may have changed while the picture decoded.
        LayoutBackground(viewport_);
        ShowBackground(true);
        LayoutImage();
        previewImage_->SetVisible(true);
        BindSkinImage(*preview_, visuals_, skin_, "MusicSelect", "Detail.Jacket");
    }
    catch (const std::exception &)
    {
        // Missing/corrupt artwork keeps the empty jacket until the selected path changes.
    }
}

void SongBackgroundPreview::Remember(const std::filesystem::path &path, ImageLease image)
{
    // The new lease is taken before the path's older one (a read for a smaller screen) ends, so a picture both
    // name stays.
    std::erase_if(recent_, [&path](const Shown &shown) { return shown.path == path; });
    recent_.push_back({path, std::move(image)});
    // The newest one is on screen and never leaves here.
    while (recent_.size() > RecentBackgrounds)
        recent_.erase(recent_.begin());
}

void SongBackgroundPreview::LayoutBackground(Size viewport)
{
    viewport_ = viewport;
    if (!chartBackground_) return;
    chartBackdrop_->SetBounds({0.0F, 0.0F, viewport.width, viewport.height});
    auto bounds = ChartBackgroundBounds(viewport, previewImageSize_, chartBackgroundOffset_);
    // The board's children use its lower-left origin, while gameplay/result use Centre.
    bounds.x += viewport.width / 2;
    bounds.y += viewport.height / 2;
    chartBackground_->SetBounds(bounds);
}

void SongBackgroundPreview::LayoutImage()
{
    if (previewImage_ == nullptr)
        return;
    const Size size{std::max(preview_->NodeSize().width - JacketRim * 2, 1.0F),
                    std::max(preview_->NodeSize().height - JacketRim * 2, 1.0F)};
    previewImage_->SetBounds({JacketRim, JacketRim, size.width, size.height});
    if (previewImageSize_.width <= 0 || previewImageSize_.height <= 0)
        return;
    const auto scale = std::max(size.width / previewImageSize_.width,
                                size.height / previewImageSize_.height);
    const Float2 uvScale{size.width / (previewImageSize_.width * scale),
                                   size.height / (previewImageSize_.height * scale)};
    RequireComponent<SpriteVisualComponent>(*previewImage_).SetUvTransform(
        uvScale, {(1 - uvScale.x) * .5F, (1 - uvScale.y) * .5F});
}

void SongBackgroundPreview::LayoutPreview(const Rect bounds)
{
    if (!preview_)
        return;
    preview_->SetBounds({bounds.x - JacketRim, bounds.y - JacketRim, bounds.width + JacketRim * 2,
                         bounds.height + JacketRim * 2});
    LayoutImage();
}

void SongBackgroundPreview::Reset() noexcept
{
    read_.Clear();
    // The sprites let go of the shown picture before the leases end.
    if (auto *const sprite = previewImage_ ? previewImage_->GetComponent<SpriteVisualComponent>() : nullptr)
        sprite->SetImage({});
    if (auto *const sprite = chartBackground_ ? chartBackground_->GetComponent<SpriteVisualComponent>() : nullptr)
        sprite->SetImage({});
    previewHandle_ = {};
    viewport_ = {};
    recent_.clear();
    previewImageSize_ = {};
    chartBackgroundOffset_ = {};
    chartBackdrop_ = chartBackground_ = preview_ = previewImage_ = nullptr;
}

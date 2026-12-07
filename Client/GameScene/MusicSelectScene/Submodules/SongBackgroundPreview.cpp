#include "SongBackgroundPreview.h"
#include "Presentation/BackgroundLayout.h"
#include "SongSelectLayout.h"
#include <algorithm>
#include <array>
#include <iterator>
#include <variant>

using namespace PhantomCore;

using namespace song_select;

namespace
{
    // The exported frame is 309px for a 196px picture at 1.5x: 5 logical px of rim per side.
    constexpr float JacketRim = 5.0F;

    // The layers draw at most two pictures and next_ holds a third; recent_ leases all three and one older one can
    // always leave.
    static_assert(SongBackgroundPreview::RecentBackgrounds > 3);

    // alpha moved toward target by at most step.
    [[nodiscard]] float Toward(const float alpha, const float target, const float step) noexcept
    {
        return alpha < target ? std::min(alpha + step, target) : std::max(alpha - step, target);
    }

    [[nodiscard]] Color Faded(const Color colour, const float alpha) noexcept
    {
        return {colour.red, colour.green, colour.blue, colour.alpha * alpha};
    }
}

void SongBackgroundPreview::CreateBackground(Visual2DNode &board)
{
    // Bottom to top: black where an offset leaves the board uncovered, the BG fading out, the selected chart's BG.
    // Without a chart BG the skin background under them shows.
    chartBackdrop_ = &CreateChartBackdrop(board, "SongBackdrop");
    previousBackground_ = &CreateSprite(board, {}, {}, "SongBackground.Previous");
    chartBackground_ = &CreateSprite(board, {}, {}, "SongBackground");
    Apply();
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
        // The same picture: a new authored offset applies at once, on the layer that draws it.
        for (auto *const held : {&current_.picture, &next_})
            if (*held && (*held)->path == path)
                (*held)->offset = chartBackgroundOffset_;
        Apply();
        return;
    }
    // A picture still being decoded, or waiting to fade in, for the previous selection is dropped as the path
    // changes. The shown BG stays until the new one is decoded.
    read_.Start(path);
    next_.reset();
    previewHandle_ = {};
    previewImageSize_ = {};
    previewImage_->SetVisible(false);
    RequireComponent<SpriteVisualComponent>(*previewImage_).SetImage({});
    BindSkinImage(*preview_, visuals_, skin_, "MusicSelect", "Detail.JacketEmpty");
    if (path.empty())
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
    const bool faded = Advance(static_cast<float>(std::max(deltaSeconds, 0.0) / FadeSeconds));
    const bool dropped = DropFadedOut();
    const bool started = StartNext();
    if (faded || dropped || started)
        Apply();
}

void SongBackgroundPreview::Show()
{
    try
    {
        auto leased = visuals_.TryLeaseImage(read_.Request().path, read_.Request().fit);
        auto *const found = std::get_if<ImageLease>(&leased);
        // Artwork that does not load keeps the empty jacket, like the failures caught below.
        if (found == nullptr)
        {
            Fail();
            return;
        }
        const ImageHandle image = found->Get();
        const auto size = DrawableImageSize(visuals_, image);
        if (!size)
        {
            Fail();
            return;
        }
        previewHandle_ = image;
        const std::filesystem::path path = read_.Request().path;
        // The sprites are set in this same call, before any frame draws the picture a replaced lease held.
        Remember(path, std::move(*found));
        previewImageSize_ = *size;
        auto &sprite = RequireComponent<SpriteVisualComponent>(*previewImage_);
        sprite.SetImage(image);
        sprite.SetTint(PureWhite);
        LayoutImage();
        previewImage_->SetVisible(true);
        BindSkinImage(*preview_, visuals_, skin_, "MusicSelect", "Detail.Jacket");
        ShowPicture({path, image, *size, chartBackgroundOffset_});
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
    const auto &path = read_.Request().path;
    const bool shown = showCurrent_ && current_.picture && current_.picture->path == path;
    const bool waiting = next_ && next_->path == path;
    if (shown || waiting)
        return;
    showCurrent_ = false;
    next_.reset();
    Apply();
}

void SongBackgroundPreview::ShowPicture(Picture picture)
{
    // A larger read of a picture already held replaces its handle everywhere in this same call (Remember ended the
    // smaller one's lease).
    for (auto *const held : {&current_.picture, &previous_.picture, &next_})
    {
        if (*held && (*held)->path == picture.path)
        {
            (*held)->image = picture.image;
            (*held)->size = picture.size;
        }
    }
    if (current_.picture && current_.picture->path == picture.path)
    {
        // The top layer already draws it (the selection came back, or a larger read): it shows without a new fade.
        current_.picture->offset = picture.offset;
        showCurrent_ = true;
        next_.reset();
    }
    else
    {
        next_ = std::move(picture);
        StartNext();
    }
    Apply();
}

bool SongBackgroundPreview::StartNext()
{
    if (!next_)
        return false;
    // A layer at 0 shows nothing, so it can take a picture at once.
    if (current_.alpha <= 0)
    {
        current_.picture = std::move(next_);
    }
    else if (previous_.alpha <= 0)
    {
        // The shown BG goes under, at the alpha it had; the new one fades in over it.
        previous_ = std::move(current_);
        current_ = {std::move(next_), 0.0F};
    }
    else
    {
        return false;
    }
    next_.reset();
    showCurrent_ = true;
    return true;
}

bool SongBackgroundPreview::Advance(const float step)
{
    if (chartBackground_ == nullptr)
        return false;
    const std::array before{backdropAlpha_, previous_.alpha, current_.alpha};
    const float target = showCurrent_ && current_.picture ? 1.0F : 0.0F;
    // Under a BG that is fully in and covers the board nothing shows: what changes there is done at once.
    if (current_.alpha >= 1 && ChartBackgroundCovers(*chartBackdrop_, *chartBackground_))
    {
        previous_.alpha = 0;
        backdropAlpha_ = target;
    }
    // Bottom to top: the backdrop, previous_, current_. What comes in waits for everything above it to settle; what
    // goes waits for anything above it to come in and anything under it to go. So no part fades through another and
    // the board never dims on the way.
    const bool currentRising = current_.alpha < target, currentFalling = current_.alpha > target;
    const bool previousFalling = previous_.alpha > 0;
    const bool backdropFalling = backdropAlpha_ > target;
    const bool aboveSettled = !currentRising && !currentFalling && !previousFalling;
    if (backdropFalling || aboveSettled)
        backdropAlpha_ = Toward(backdropAlpha_, target, step);
    if (!currentRising && !backdropFalling)
        previous_.alpha = Toward(previous_.alpha, 0, step);
    const bool underGone = !backdropFalling && !previousFalling;
    if (currentRising || underGone)
        current_.alpha = Toward(current_.alpha, target, step);
    return before != std::array{backdropAlpha_, previous_.alpha, current_.alpha};
}

bool SongBackgroundPreview::DropFadedOut() noexcept
{
    bool dropped = false;
    if (previous_.picture && previous_.alpha <= 0)
    {
        previous_.picture.reset();
        dropped = true;
    }
    const bool currentGone = !showCurrent_ && current_.alpha <= 0;
    if (current_.picture && currentGone)
    {
        current_.picture.reset();
        dropped = true;
    }
    return dropped;
}

void SongBackgroundPreview::Apply()
{
    if (chartBackground_ == nullptr)
        return;
    const auto draw = [](Visual2DNode &node, const Layer &layer) {
        auto &sprite = RequireComponent<SpriteVisualComponent>(node);
        sprite.SetImage(layer.picture ? layer.picture->image : ImageHandle{});
        sprite.SetTint(Faded(PureWhite, layer.alpha));
        node.SetVisible(layer.picture.has_value());
    };
    draw(*previousBackground_, previous_);
    draw(*chartBackground_, current_);
    RequireComponent<SpriteVisualComponent>(*chartBackdrop_).SetTint(Faded(ChartBackgroundEdge, backdropAlpha_));
    chartBackdrop_->SetVisible(backdropAlpha_ > 0);
    LayoutBackground(viewport_);
}

bool SongBackgroundPreview::Drawn(const std::filesystem::path &path) const noexcept
{
    const auto holds = [&path](const std::optional<Picture> &picture) { return picture && picture->path == path; };
    return holds(current_.picture) || holds(previous_.picture) || holds(next_);
}

void SongBackgroundPreview::Remember(const std::filesystem::path &path, ImageLease image)
{
    // The new lease is taken before the path's older one (a read for a smaller screen) ends, so a picture both
    // name stays.
    std::erase_if(recent_, [&path](const Shown &shown) { return shown.path == path; });
    recent_.push_back({path, std::move(image)});
    // The oldest leave first, but never the newest (the selected chart's) nor one a layer draws or next_ holds.
    while (recent_.size() > RecentBackgrounds)
    {
        const auto newest = std::prev(recent_.end());
        recent_.erase(std::find_if(recent_.begin(), newest, [this](const Shown &shown) { return !Drawn(shown.path); }));
    }
}

void SongBackgroundPreview::LayoutBackground(Size viewport)
{
    viewport_ = viewport;
    if (!chartBackground_) return;
    // The board places its children from its lower-left corner, so its centre is half its size in.
    const ChartBackgroundScreen screen{viewport, {viewport.width / 2, viewport.height / 2}};
    const auto layout = [&](Visual2DNode &node, const Layer &layer) {
        const Picture *const picture = layer.picture ? &*layer.picture : nullptr;
        LayoutChartBackground(*chartBackdrop_, node, screen, picture ? picture->size : Size{},
                              picture ? picture->offset : Point{});
    };
    layout(*previousBackground_, previous_);
    layout(*chartBackground_, current_);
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
    // The sprites let go of the shown pictures before the leases end.
    for (auto *const node : {previewImage_, chartBackground_, previousBackground_})
        if (auto *const sprite = node ? node->GetComponent<SpriteVisualComponent>() : nullptr)
            sprite->SetImage({});
    previewHandle_ = {};
    viewport_ = {};
    current_ = {};
    previous_ = {};
    next_.reset();
    backdropAlpha_ = 0;
    showCurrent_ = false;
    recent_.clear();
    previewImageSize_ = {};
    chartBackgroundOffset_ = {};
    chartBackdrop_ = chartBackground_ = previousBackground_ = preview_ = previewImage_ = nullptr;
}

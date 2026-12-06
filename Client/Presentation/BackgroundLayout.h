#pragma once
#include "PhantomCore.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

// Logical height of the play screen; chart BG offsets are in these units.
inline constexpr float ChartBackgroundReferenceHeight = 720;

// The size of an image that can be laid out; empty when the image is gone or has no area.
[[nodiscard]] inline std::optional<PhantomCore::Size> DrawableImageSize(const PhantomCore::ScreenVisual2DManager &visuals,
                                                                        const PhantomCore::ImageHandle image)
{
    const auto size = visuals.GetImageSize(image);
    const bool drawable = size && size->width > 0 && size->height > 0;
    return drawable ? size : std::nullopt;
}

// The screen pixels a logical box covers at pixelScale (screen pixels per logical unit): the box an image drawn
// there is read to cover. The engine rounds it to a size step and reads no more of the file than that step needs.
[[nodiscard]] inline PhantomCore::ImageFit ImageFitFor(const PhantomCore::Size logical, const float pixelScale)
{
    const auto pixels = [pixelScale](const float side)
    { return static_cast<std::uint32_t>(std::ceil(std::max(0.0F, side * pixelScale))); };
    return {pixels(logical.width), pixels(logical.height)};
}

// The fit of a chart BG that fills a screen of viewport pixels. Song select, the loading screen and the play screen
// read the BG at this fit, so for one window they ask the registry for the same step and share its handle.
[[nodiscard]] inline PhantomCore::ImageFit ScreenImageFit(const PhantomCore::Size viewport)
{
    return ImageFitFor(viewport, 1.0F);
}

// Whether an image read for held must be read again for wanted: only when wanted needs a larger size step. A smaller
// one keeps the image it has (its mip levels draw it smaller), so resizing a window reads rarely. A held fit of
// {0, 0} read the file's size, which no step grows past.
[[nodiscard]] inline bool ImageFitGrew(const PhantomCore::ImageFit held, const PhantomCore::ImageFit wanted) noexcept
{
    const std::uint32_t heldStep = PhantomCore::ImageFitStep(held);
    return heldStep != 0 && PhantomCore::ImageFitStep(wanted) > heldStep;
}

// Centre-origin bounds that cover the viewport at the authored centre offset.
inline PhantomCore::Rect ChartBackgroundBounds(PhantomCore::Size viewport, PhantomCore::Size image, PhantomCore::Point offset = {})
{
    if (image.width <= 0 || image.height <= 0)
        return {-viewport.width / 2, -viewport.height / 2, viewport.width, viewport.height};
    const float scale = std::max((viewport.width + 2 * std::abs(offset.x)) / image.width,
                                 (viewport.height + 2 * std::abs(offset.y)) / image.height);
    const float width = image.width * scale, height = image.height * scale;
    return {-width / 2 + offset.x, -height / 2 + offset.y, width, height};
}

// The largest rectangle with the image's ratio inside `area`, centred, so the whole image shows (contain).
// Without an image size it is the area itself.
inline PhantomCore::Rect ContainedImageBounds(PhantomCore::Rect area, PhantomCore::Size image)
{
    if (image.width <= 0 || image.height <= 0)
        return area;
    const float scale = std::min(area.width / image.width, area.height / image.height);
    const float width = image.width * scale, height = image.height * scale;
    return {area.x + (area.width - width) / 2, area.y + (area.height - height) / 2, width, height};
}

// The part of the chart BG that `visible` shows of a play screen, as texture coordinates: x and y are the
// top-left corner (v grows downwards) and width/height the extent. `screen` is the play viewport and
// `visible` a centre-origin rectangle inside it (+Y up), both in play units (720 high).
inline PhantomCore::Rect ChartBackgroundCrop(PhantomCore::Size screen, PhantomCore::Rect visible, PhantomCore::Size image,
                                             PhantomCore::Point offset = {})
{
    const auto bounds = ChartBackgroundBounds(screen, image, offset);
    const float top = bounds.y + bounds.height;
    return {(visible.x - bounds.x) / bounds.width, (top - (visible.y + visible.height)) / bounds.height,
            visible.width / bounds.width, visible.height / bounds.height};
}

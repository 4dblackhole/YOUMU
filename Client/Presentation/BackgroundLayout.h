#pragma once
#include "PhantomCore.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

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

// The whole of a viewport as a centre-origin rectangle.
[[nodiscard]] inline PhantomCore::Rect CenteredScreenRect(const PhantomCore::Size viewport) noexcept
{
    return {-viewport.width / 2, -viewport.height / 2, viewport.width, viewport.height};
}

// Centre-origin bounds of a chart BG, as osu! places one: the image covers the viewport at its own ratio, then moves
// by the centre offset (in the viewport's units). Its size does not depend on the offset, so a moved image leaves an
// edge on the side it moves away from; the screen shows CreateChartBackdrop there. Without an image size it is the
// viewport and the offset does not apply.
[[nodiscard]] inline PhantomCore::Rect ChartBackgroundBounds(const PhantomCore::Size viewport,
                                                             const std::optional<PhantomCore::Size> image,
                                                             const PhantomCore::Point offset = {}) noexcept
{
    if (!image || image->width <= 0 || image->height <= 0)
        return CenteredScreenRect(viewport);
    const float scale = std::max(viewport.width / image->width, viewport.height / image->height);
    const float width = image->width * scale, height = image->height * scale;
    return {-width / 2 + offset.x, -height / 2 + offset.y, width, height};
}

// The colour of the screen a moved chart BG leaves uncovered: black, as in osu!.
inline constexpr PhantomCore::Color ChartBackgroundEdge{0, 0, 0, 1};

// A flat ChartBackgroundEdge panel that a screen places behind its chart BG; LayoutChartBackground sizes it.
[[nodiscard]] inline PhantomCore::Visual2DNode &CreateChartBackdrop(PhantomCore::Visual2DNode &parent, std::string name)
{
    auto &backdrop = PhantomCore::CreatePanel(parent, {}, std::move(name));
    auto *const sprite = backdrop.GetComponent<PhantomCore::SpriteVisualComponent>();
    if (sprite == nullptr)
        throw std::logic_error("A chart backdrop has no sprite."); // style-allow(throw): CreatePanel always makes one; a missing sprite is a programming error.
    sprite->SetTint(ChartBackgroundEdge);
    return backdrop;
}

// A screen that shows a chart BG: its size in its own logical units, and where its centre lies in the parent of the
// BG nodes (song select's board places its children from its lower-left corner; the other screens from the centre).
struct ChartBackgroundScreen
{
    PhantomCore::Size size;
    PhantomCore::Point centre{};
};

// Lays out a screen's chart BG and the backdrop under it; every screen with a chart BG calls this on each layout.
// image: the BG's size, none without a BG (the BG node then fills the screen and the offset does not apply).
// offset: the chart's authored offset, in units of a ChartBackgroundReferenceHeight-high screen; it is scaled to the
// screen's height here.
inline void LayoutChartBackground(PhantomCore::Visual2DNode &backdrop, PhantomCore::Visual2DNode &background,
                                  const ChartBackgroundScreen &screen, const std::optional<PhantomCore::Size> image,
                                  const PhantomCore::Point offset)
{
    const float scale = screen.size.height / ChartBackgroundReferenceHeight;
    const auto placed = [&screen](const PhantomCore::Rect bounds) -> PhantomCore::Rect
    { return {bounds.x + screen.centre.x, bounds.y + screen.centre.y, bounds.width, bounds.height}; };
    backdrop.SetBounds(placed(CenteredScreenRect(screen.size)));
    background.SetBounds(placed(ChartBackgroundBounds(screen.size, image, {offset.x * scale, offset.y * scale})));
}

// How far, in logical units, a chart BG may fall short of an edge and still count as covering it (float rounding of
// an exact cover).
inline constexpr float ChartBackgroundCoverTolerance = 0.01F;

// Whether a chart BG laid out by LayoutChartBackground leaves none of its backdrop (the whole screen) uncovered.
[[nodiscard]] inline bool ChartBackgroundCovers(const PhantomCore::Visual2DNode &backdrop,
                                                const PhantomCore::Visual2DNode &background) noexcept
{
    const PhantomCore::Rect screen = backdrop.Bounds(), image = background.Bounds();
    constexpr float slack = ChartBackgroundCoverTolerance;
    const bool across = image.x <= screen.x + slack && image.x + image.width >= screen.x + screen.width - slack;
    const bool down = image.y <= screen.y + slack && image.y + image.height >= screen.y + screen.height - slack;
    return across && down;
}

// The largest rectangle with the image's ratio inside `area`, centred, so the whole image shows (contain).
// Without an image size it is the area itself.
inline PhantomCore::Rect ContainedImageBounds(PhantomCore::Rect area, std::optional<PhantomCore::Size> image)
{
    if (!image || image->width <= 0 || image->height <= 0)
        return area;
    const float scale = std::min(area.width / image->width, area.height / image->height);
    const float width = image->width * scale, height = image->height * scale;
    return {area.x + (area.width - width) / 2, area.y + (area.height - height) / 2, width, height};
}

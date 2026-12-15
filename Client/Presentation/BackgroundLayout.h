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

// The tint of a screen's chart BG node at a brightness (0..1, osu!'s background dim): the image darkened toward black,
// or the plain sky colour of a screen without one.
[[nodiscard]] inline PhantomCore::Color ChartBackgroundTint(const bool image, const float brightness) noexcept
{
    const PhantomCore::Color base = image ? PhantomCore::Color{1, 1, 1, 1} : PhantomCore::Color{0.941F, 0.973F, 1.0F, 1.0F};
    const float b = std::clamp(brightness, 0.0F, 1.0F);
    return {base.red * b, base.green * b, base.blue * b, 1.0F};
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

// What a box that shows a chart BG as a screen does (ChartBackgroundBounds) draws, for a canvas that cannot clip: the
// part of the box the image covers and the part of the image (UV, top-left origin) shown there.
struct ChartBackgroundCrop
{
    PhantomCore::Rect bounds;
    PhantomCore::Float2 uvScale{1, 1};
    PhantomCore::Float2 uvOffset{};
};

// The crop of a chart BG in `box` (top-left origin, y down) moved by `offset` in the box's units (x right, y up, as the
// play screen's). None when the image has no size or the offset moves it wholly out of the box.
[[nodiscard]] inline std::optional<ChartBackgroundCrop> CropChartBackground(const PhantomCore::Rect box,
                                                                           const std::optional<PhantomCore::Size> image,
                                                                           const PhantomCore::Point offset) noexcept
{
    if (!image || image->width <= 0 || image->height <= 0)
        return std::nullopt;
    const auto centred = ChartBackgroundBounds({box.width, box.height}, image, offset);
    // From the box's centre and y up to its top-left corner and y down.
    const float left = box.x + box.width / 2 + centred.x;
    const float top = box.y + box.height / 2 - centred.y - centred.height;
    const float x0 = std::max(left, box.x), y0 = std::max(top, box.y);
    const float x1 = std::min(left + centred.width, box.x + box.width);
    const float y1 = std::min(top + centred.height, box.y + box.height);
    if (x1 <= x0 || y1 <= y0)
        return std::nullopt;
    return ChartBackgroundCrop{{x0, y0, x1 - x0, y1 - y0},
                               {(x1 - x0) / centred.width, (y1 - y0) / centred.height},
                               {(x0 - left) / centred.width, (y0 - top) / centred.height}};
}

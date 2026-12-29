#include "DrawnOnce.h"
#include "Presentation/NodeParts.h"
#include "Presentation/RectangleBatchVisual.h"
#include "Presentation/UiColors.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <variant>

using namespace PhantomCore;

namespace
{
    // Whole pixels of the window, and the part of the parent they are.
    struct Pixels
    {
        Size size;
        Rect covered;
    };
    // Each pixel of the image is shown as it was drawn: the area grows to the pixels it touches.
    [[nodiscard]] Pixels PixelsOf(const Visual2DCanvas &canvas, const Visual2DNode &parent, const Rect area)
    {
        const Rect bounds = parent.BoundsInCanvas();
        const float scale = canvas.PixelScale() * bounds.width / parent.NodeSize().width;
        // The parent's corner is measured from the window's corner, from the bottom like the Canvas.
        const auto logical = canvas.LogicalSize();
        const Point corner{(logical.width * 0.5F + bounds.x) * canvas.PixelScale(),
                           (logical.height * 0.5F + bounds.y) * canvas.PixelScale()};
        const float left = std::floor(corner.x + area.x * scale), bottom = std::floor(corner.y + area.y * scale);
        const Size size{std::max(std::ceil(corner.x + (area.x + area.width) * scale) - left, 1.0F),
                        std::max(std::ceil(corner.y + (area.y + area.height) * scale) - bottom, 1.0F)};
        return {size, {(left - corner.x) / scale, (bottom - corner.y) / scale, size.width / scale, size.height / scale}};
    }
    // Empty when there is none.
    [[nodiscard]] ImageLease ImageOf(ScreenVisual2DManager &visuals, const Pixels &pixels,
                                     const std::vector<RectanglePrimitive> &rectangles, const std::string &name)
    {
        const Rect &covered = pixels.covered;
        Visual2DCanvas picture{{covered.width, covered.height}};
        picture.SetViewportSize(pixels.size);
        auto &parts = picture.CreateNode(Anchor::BottomLeft, name);
        parts.SetBounds({-covered.x, -covered.y, covered.width, covered.height});
        parts.AddComponent<RectangleBatchVisual>(rectangles);
        auto drawn = visuals.LeaseCanvasImage(picture, static_cast<std::uint32_t>(pixels.size.width),
                                              static_cast<std::uint32_t>(pixels.size.height));
        auto *const image = std::get_if<ImageLease>(&drawn);
        return image != nullptr ? std::move(*image) : ImageLease{};
    }
} // namespace

DrawnOnce ShowDrawnOnce(ScreenVisual2DManager *const visuals, const Visual2DCanvas &canvas, Visual2DNode &parent,
                        const Rect area, std::vector<RectanglePrimitive> rectangles, std::string name)
{
    if (visuals != nullptr)
    {
        const auto pixels = PixelsOf(canvas, parent, area);
        if (auto image = ImageOf(*visuals, pixels, rectangles, name))
        {
            auto &sprite = CreateSprite(parent, pixels.covered, image.Get(), std::move(name));
            ui_node::PaintSprite(sprite, ui_colors::White);
            return {sprite, std::move(image)};
        }
    }
    auto &direct = parent.CreateChild(std::move(name));
    direct.SetSize(parent.NodeSize());
    direct.AddComponent<RectangleBatchVisual>(std::move(rectangles));
    return {direct, {}};
}

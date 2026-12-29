#include "ScreenCut.h"

#include "Presentation/Gameplay/GameplaySupport.h"

#include <algorithm>
#include <cmath>
#include <variant>

using namespace PhantomCore;

namespace
{
    // The lease of a picture that was made; an empty one when the renderer made none.
    [[nodiscard]] ImageLease LeaseOf(std::variant<ImageLease, std::string> made)
    {
        auto *const lease = std::get_if<ImageLease>(&made);
        return lease != nullptr ? std::move(*lease) : ImageLease{};
    }
} // namespace

void ScreenCut::Begin(const Visual2DCanvas &screen)
{
    Reset();
    begun_ = true;
    const Size logical = screen.LogicalSize();
    const float scale = screen.PixelScale();
    width_ = static_cast<std::uint32_t>(std::max(std::lround(logical.width * scale), 1L));
    height_ = static_cast<std::uint32_t>(std::max(std::lround(logical.height * scale), 1L));
    whole_ = LeaseOf(visuals_->LeaseCanvasImage(screen, width_, height_));
}

void ScreenCut::Update()
{
    if (!whole_ || Ready())
        return;
    upper_ = MakeHalf(true);
    lower_ = MakeHalf(false);
    // One half without the other is of no use.
    if (!Ready())
        Reset();
}

ImageLease ScreenCut::MakeHalf(const bool upper) const
{
    const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
    // One unit of the picture's Canvas is one pixel.
    Visual2DCanvas picture{{width, height}};
    picture.SetViewportSize({width, height});
    auto &root = picture.CreateNode(Anchor::BottomLeft, "ScreenCut");
    root.SetBounds({0.0F, 0.0F, width, height});
    for (std::uint32_t left = 0; left < width_; left += StripPixels)
    {
        const auto from = static_cast<float>(left), to = static_cast<float>(std::min(left + StripPixels, width_));
        // How high the line is above the picture's bottom at the strip's middle.
        const float line = std::clamp(height * 0.5F + ScreenCutRise * ((from + to) * 0.5F - width * 0.5F), 0.0F, height);
        const float bottom = upper ? line : 0.0F, top = upper ? height : line;
        if (top <= bottom)
            continue;
        auto &strip = CreateSprite(root, {from, bottom, to - from, top - bottom}, whole_.Get(), "Strip");
        // A picture's rows go down from its top; the Canvas goes up from its bottom.
        RequireComponent<SpriteVisualComponent>(strip).SetUvTransform({(to - from) / width, (top - bottom) / height},
                                                                     {from / width, (height - top) / height});
    }
    return LeaseOf(visuals_->LeaseCanvasImage(picture, width_, height_));
}

void ScreenCut::Reset() noexcept
{
    upper_ = {};
    lower_ = {};
    whole_ = {};
    begun_ = false;
}

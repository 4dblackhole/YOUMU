#include "RecordPerfectLamp.h"
#include "Presentation/UiColors.h"
#include "SongSelectLayout.h"
#include <algorithm>
#include <cmath>

using namespace PhantomCore;
using namespace song_select;

namespace
{
    // The band is this many slices from top to bottom.
    constexpr int Slices = 26;
    // The edge on each side of the band.
    constexpr float EdgeWidth = 1.0F;
    // The colours on the band at one moment are this much of the rainbow, top to bottom, this far from white.
    constexpr float HueSpan = 0.9F, Saturation = 0.38F;
    // The white streak crosses the band this many times a cycle; it fades out this far from its middle, in band heights.
    constexpr float StreaksPerCycle = 2.0F, StreakReach = 0.16F;

    [[nodiscard]] float Fraction(const float value) noexcept
    {
        return value - std::floor(value);
    }
} // namespace

Color RecordPerfectLamp::ColorAt(const float position, const float turn) noexcept
{
    const Color pale = ui_colors::Hue(position * HueSpan + turn, Saturation);
    const float fromStreak = std::abs(Fraction(position + StreaksPerCycle * turn) - 0.5F);
    const float white = std::max(0.0F, 1.0F - fromStreak / StreakReach);
    const auto towardWhite = [white](const float channel) { return channel + (1.0F - channel) * white; };
    return {towardWhite(pale.red), towardWhite(pale.green), towardWhite(pale.blue), 1.0F};
}

RecordPerfectLamp::RecordPerfectLamp(Visual2DNode &row, const ImageHandle band, const Float2 rowSize)
{
    auto &edge = CreateSprite(row, {-EdgeWidth * 2.0F, 0.0F, rowSize.x, rowSize.y}, band, EdgeName);
    RequireComponent<SpriteVisualComponent>(edge).SetTint(ui_colors::theme::PerfectEdge);
    const float sliceHeight = rowSize.y / Slices, sliceOfPicture = 1.0F / Slices;
    slices_.reserve(Slices);
    for (int slice = 0; slice < Slices; ++slice)
    {
        // Bounds go up from the row's bottom, the picture down from its top.
        const float bottom = rowSize.y - sliceHeight * static_cast<float>(slice + 1);
        auto &node = CreateSprite(row, {-EdgeWidth, bottom, rowSize.x, sliceHeight}, band, SliceName);
        RequireComponent<SpriteVisualComponent>(node).SetUvTransform({1.0F, sliceOfPicture},
                                                                    {0.0F, sliceOfPicture * static_cast<float>(slice)});
        slices_.emplace_back(node);
    }
    Show(0.0F);
}

void RecordPerfectLamp::Show(const float turn)
{
    for (std::size_t slice = 0; slice < slices_.size(); ++slice)
    {
        const float position = (static_cast<float>(slice) + 0.5F) / static_cast<float>(slices_.size());
        RequireComponent<SpriteVisualComponent>(*slices_[slice]).SetTint(ColorAt(position, turn));
    }
}

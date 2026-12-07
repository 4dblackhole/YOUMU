#pragma once

// Reads the data that only one kind of Visual2D draw packet carries, and the order nodes draw in, for tests that
// inspect what a Canvas draws.

#include "PhantomCore.h"

#include <tuple>
#include <variant>
#include <vector>

// The text content of a Text packet; null for another kind.
[[nodiscard]] inline const PhantomCore::TextContent *PacketText(const PhantomCore::DrawPacket &packet) noexcept
{
    const auto *text = std::get_if<PhantomCore::TextPacket>(&packet.content);
    return text != nullptr ? text->text.get() : nullptr;
}

// The text offset of a Text packet; zero for another kind.
[[nodiscard]] inline PhantomCore::Point PacketTextOffset(const PhantomCore::DrawPacket &packet) noexcept
{
    const auto *text = std::get_if<PhantomCore::TextPacket>(&packet.content);
    return text != nullptr ? text->textOffset : PhantomCore::Point{};
}

// The image of an Image packet; empty for another kind.
[[nodiscard]] inline PhantomCore::ImageHandle PacketImage(const PhantomCore::DrawPacket &packet) noexcept
{
    const auto *image = std::get_if<PhantomCore::ImagePacket>(&packet.content);
    return image != nullptr ? image->image : PhantomCore::ImageHandle{};
}

// Whether lower draws under upper, two children of one parent. Siblings draw in ZIndex order, then in the order they
// were added (the engine's stacking rule).
[[nodiscard]] inline bool DrawsBelow(const PhantomCore::Visual2DNode &lower, const PhantomCore::Visual2DNode &upper) noexcept
{
    const auto *const parent = lower.Parent();
    if (parent == nullptr || parent != upper.Parent())
        return false;
    if (lower.ZIndex() != upper.ZIndex())
        return lower.ZIndex() < upper.ZIndex();
    for (const auto &child : parent->Children())
    {
        if (child.get() == &lower)
            return true;
        if (child.get() == &upper)
            return false;
    }
    return false;
}

// Whether a node's sprite draws in exactly color (a flat panel's tint).
[[nodiscard]] inline bool HasTint(const PhantomCore::Visual2DNode &node, const PhantomCore::Color color) noexcept
{
    const auto *const sprite = node.GetComponent<PhantomCore::SpriteVisualComponent>();
    if (sprite == nullptr)
        return false;
    const auto &tint = sprite->Style().normal;
    return std::tie(tint.red, tint.green, tint.blue, tint.alpha) == std::tie(color.red, color.green, color.blue, color.alpha);
}

// The shared geometry of a rectangle batch packet; null for another kind.
[[nodiscard]] inline const std::vector<PhantomCore::RectanglePrimitive> *PacketBatch(
    const PhantomCore::DrawPacket &packet) noexcept
{
    const auto *batch = std::get_if<PhantomCore::RectangleBatchPacket>(&packet.content);
    return batch != nullptr ? batch->rectangles.get() : nullptr;
}

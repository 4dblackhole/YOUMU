#pragma once

// Reads the data that only one kind of Visual2D draw packet carries, for tests that inspect a draw list.

#include "PhantomCore.h"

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

// The shared geometry of a rectangle batch packet; null for another kind.
[[nodiscard]] inline const std::vector<PhantomCore::RectanglePrimitive> *PacketBatch(
    const PhantomCore::DrawPacket &packet) noexcept
{
    const auto *batch = std::get_if<PhantomCore::RectangleBatchPacket>(&packet.content);
    return batch != nullptr ? batch->rectangles.get() : nullptr;
}

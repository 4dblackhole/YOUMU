#pragma once
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include <cstdint>
#include <string_view>
#include <unordered_map>

// The text contents of the editor's draw packets, kept from one build to the next by everything that makes one:
// the text, its size, alignment and weight, and whether it takes the number face. The renderer keeps a content's
// layout while the content lives, so a caption that did not change is neither allocated nor laid out again.
class EditorTextCache
{
  public:
    // fonts: the game client's (through the editor view) or a test's; it outlives the cache.
    explicit EditorTextCache(const UiFonts &fonts) noexcept : fonts_(fonts) {}
    EditorTextCache(const EditorTextCache &) = delete;
    EditorTextCache &operator=(const EditorTextCache &) = delete;
    struct Style
    {
        float size{};
        PhantomCore::TextAlignment alignment{};
        std::uint16_t weight{};
        bool number{};
        bool operator==(const Style &) const = default;
    };
    // Shared because TextPacket::text is a shared handle: the renderer holds a copy while it draws the packet.
    [[nodiscard]] PhantomCore::TextContentHandle Get(std::wstring_view text, Style style);
    // Drops the contents the build that just ended did not use.
    void EndBuild();
    void Clear() noexcept { entries_.clear(); }

  private:
    // The text views the content's own string, which lives as long as the entry.
    struct Key
    {
        std::wstring_view text;
        Style style;
        bool operator==(const Key &) const = default;
    };
    struct KeyHash
    {
        [[nodiscard]] std::size_t operator()(const Key &key) const noexcept;
    };
    struct Entry
    {
        PhantomCore::TextContentHandle content;
        std::uint64_t build{};
    };
    PhantomCore::Borrowed<const UiFonts> fonts_;
    std::unordered_map<Key, Entry, KeyHash> entries_;
    std::uint64_t build_{};
};

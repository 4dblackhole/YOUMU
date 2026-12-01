#include "EditorTextCache.h"
#include "Presentation/UiFonts.h"
#include <bit>
#include <functional>
#include <memory>
#include <string>
using namespace PhantomCore;

std::size_t EditorTextCache::KeyHash::operator()(const Key &key) const noexcept
{
    std::size_t hash = std::hash<std::wstring_view>{}(key.text);
    const auto mix = [&hash](std::size_t value) { hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6) + (hash >> 2); };
    // Equal sizes must hash alike; -0 and 0 compare equal.
    mix(key.style.size == 0 ? 0 : std::bit_cast<std::uint32_t>(key.style.size));
    mix(static_cast<std::size_t>(key.style.alignment));
    mix(key.style.weight);
    mix(key.style.number ? 1 : 0);
    return hash;
}

TextContentHandle EditorTextCache::Get(std::wstring_view text, Style style)
{
    auto found = entries_.find({text, style});
    if (found == entries_.end())
    {
        TextFont font;
        std::uint16_t weight = style.weight;
        if (style.number)
        {
            auto face = ui_fonts::Number(style.weight);
            font = std::move(face.font);
            weight = face.weight;
        }
        else
            font = ui_fonts::Text(text);
        auto content = std::make_shared<const TextContent>(
            TextContent{std::wstring(text), std::move(font), style.size, style.alignment, {}, weight});
        const Key key{content->value, style};
        found = entries_.emplace(key, Entry{std::move(content), build_}).first;
    }
    found->second.build = build_;
    return found->second.content;
}

void EditorTextCache::EndBuild()
{
    std::erase_if(entries_, [this](const auto &entry) { return entry.second.build != build_; });
    ++build_;
}

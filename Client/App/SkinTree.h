#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

// The tree of places a skin can be chosen for. A place is a dotted name (Taiko.Circle.Highlight): the place above it is
// the name without its last part, and the groups have theirs in the table of SkinTree.cpp. Whole is above all.
// The leaves hold the elements of skin.ini (<section>.<key>); pictures made for each other, as a button and its hovered
// picture or a note and the overlay on it, share one leaf, so they come from one skin.
namespace skin_tree
{
    inline constexpr std::string_view Whole = "All";

    // A place that holds others and has a name in the language files (SkinPlaces.<name>).
    struct Group
    {
        std::string_view name;
        std::string_view above; // Empty for Whole.
    };
    // Every group after the one it is in, in the order the player sees them. Whole is the first.
    [[nodiscard]] std::span<const Group> Groups() noexcept;

    // Whether skin.ini may have this section with files.
    [[nodiscard]] bool IsSection(std::string_view section) noexcept;
    // The section whose files a skin made before `section` existed has them in, or empty.
    [[nodiscard]] std::string_view FormerSection(std::string_view section) noexcept;
    // The element a key of a section names. A key written under its former section is the same element.
    [[nodiscard]] std::string ElementOf(std::string_view section, std::string_view key);
    // The leaf an element belongs to. An element the table does not know is a leaf of its own.
    [[nodiscard]] std::string PlaceOf(std::string_view element);
    // Where an element stands among the others for the player: the ones of one row of the table are equal.
    [[nodiscard]] std::size_t OrderOf(std::string_view element) noexcept;
    // The place above, or empty for Whole.
    [[nodiscard]] std::string_view Above(std::string_view place) noexcept;
    // Whether `place` is `ancestor` or below it.
    [[nodiscard]] bool IsWithin(std::string_view place, std::string_view ancestor) noexcept;
} // namespace skin_tree

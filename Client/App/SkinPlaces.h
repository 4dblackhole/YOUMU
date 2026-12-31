#pragma once
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The skin tree (App/SkinTree.h) as the player goes through it: the groups, and right below each group the leaves in it.
// A place between a group and its leaf (Taiko.Circle.Highlight) is part of the leaf's label, as skin.ini writes it.
struct SkinPlace
{
    std::string name; // As Skins/skin.ini names it.
    // What a leaf is called inside its group (Highlight.Glow); empty for a group, whose name is in the language files.
    std::string label;
    std::optional<std::size_t> above; // The index of the group it is in; none for the whole.
    std::size_t depth{};
    std::vector<std::size_t> below; // The groups and leaves right below it.
    // The elements of every leaf at or below it.
    std::vector<std::string> pictures, sounds;

    [[nodiscard]] bool IsLeaf() const noexcept { return !label.empty(); }
};

class SkinPlaces final
{
  public:
    // files: the elements to place and their files (the Default Skin has one for each).
    explicit SkinPlaces(const std::map<std::string, std::filesystem::path, std::less<>> &files);

    // The whole is the first.
    [[nodiscard]] std::span<const SkinPlace> All() const noexcept { return all_; }
    [[nodiscard]] std::optional<std::size_t> Find(std::string_view name) const noexcept;

  private:
    void Add(const std::string &element, bool sound);
    // The leaf's index, made when the element is the first of it.
    [[nodiscard]] std::size_t LeafOf(std::string_view element);

    std::vector<SkinPlace> all_;
};

#pragma once
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Every file skin.ini names: pictures and sounds. Resolved once per skin selection, never from the rendering loop. The
// Default Skin has a file for every element: an empty path is one whose file is gone, or an element only a skin names.
struct SkinImages
{
    // By element (skin_tree::ElementOf): the set's own file, or the Default Skin's.
    std::map<std::string, std::filesystem::path, std::less<>> paths;
    // The leaves of the skin tree the set has a file of its own for.
    std::set<std::string, std::less<>> ownPlaces;
    std::vector<std::string> diagnostics;
};
[[nodiscard]] SkinImages LoadSkinImages(const std::filesystem::path &skinRoot,
                                        const std::filesystem::path &defaultSkinRoot);

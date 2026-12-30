#pragma once
#include "Catalog/SongCatalog.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

// A .osu chart of the song list, to be imported under the names the list shows.
struct ListedOsuChart
{
    std::filesystem::path file;
    MusicDocument music; // Its song's.
    std::string chartName;
};
// What an import reads: every .osu file directly in a folder, by the names they have, or charts of the song list.
using OsuImportSource = std::variant<std::filesystem::path, std::vector<ListedOsuChart>>;

// The charts of a listed .osu song: one of them, or all without `pattern`.
[[nodiscard]] std::vector<ListedOsuChart> ListedOsuCharts(const SongCatalogEntry &song,
                                                          std::optional<std::size_t> pattern);
// The name list (OsuTaikoConverter's --names) that makes the converter call the charts what the song list does.
[[nodiscard]] std::string OsuNameList(std::span<const ListedOsuChart> charts);

#pragma once
#include "Catalog/SongCatalog.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

// One .osu chart as a song list shows it: the names of its song, and its pattern without the paths and the hash, which
// the catalog adds. The background and the audio file are relative to the .osu file's folder.
struct OsuListedChart
{
    MusicDocument music;
    SongCatalogPattern chart;
    // There only to make a mapset of several songs long enough for osu!'s upload rules. Such a folder leaves it out.
    bool blank{};
};

struct OsuFileReading
{
    std::string audio; // The audio file a .osu file of any mode names, as it spells it; empty without one.
    // Nothing for a file of a mode the game does not play; the Error, at its line, of one that cannot be played.
    std::optional<std::variant<OsuListedChart, Diagnostic>> chart;
};

// Reads what a song list shows from the text of a .osu file. The rules are the OsuTaikoConverter library's, which only
// the game links (GameFlow/OsuChartReader.h). A reader keeps no state, so any number of threads may use one at once.
class IOsuListReader
{
  public:
    virtual ~IOsuListReader() = default;
    // `path` only names the file in what is returned.
    [[nodiscard]] virtual OsuFileReading Read(std::string_view text, const std::filesystem::path &path) const = 0;
};

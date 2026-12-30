#pragma once
#include "Catalog/SongCatalog.h"

#include <filesystem>
#include <optional>
#include <span>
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

// What a .osu file of any mode says of its song and itself, as it spells them. A name it lacks is empty.
struct OsuFileNames
{
    std::string title, titleUnicode, artist, artistUnicode, version, audio;
};

struct OsuFileReading
{
    OsuFileNames names;
    // Nothing for a file of a mode the game does not play; the Error, at its line, of one that cannot be played.
    std::optional<std::variant<OsuListedChart, Diagnostic>> chart;
};

// What the .osu files of one folder are together.
struct OsuFolderKind
{
    bool severalAudios{}; // The folder holds several songs, so its blank charts are no songs.
    bool pack{};          // Its charts carry the pack's name for a title; their own names are guessed.
};
// A chart of a pack, to be named.
struct OsuPackChart
{
    const OsuFileNames &names;
    OsuListedChart &chart;
};

// Reads what a song list shows from the text of a .osu file. The rules are the OsuTaikoConverter library's, which only
// the game links (GameFlow/OsuChartReader.h). A reader keeps no state, so any number of threads may use one at once.
class IOsuListReader
{
  public:
    virtual ~IOsuListReader() = default;
    // `path` only names the file in what is returned.
    [[nodiscard]] virtual OsuFileReading Read(std::string_view text, const std::filesystem::path &path) const = 0;
    // `files` is every .osu file of the folder, whatever its mode.
    [[nodiscard]] virtual OsuFolderKind KindOf(std::span<const OsuFileNames *const> files) const = 0;
    // Gives charts of packs the song and chart names their difficulty names and `library`, the files of the whole Songs
    // folder, tell. A chart they tell nothing of keeps its names.
    virtual void NamePackCharts(std::span<const OsuFileNames *const> library,
                                std::span<const OsuPackChart> charts) const = 0;
};

#pragma once
#include "Model/Submodules/MusicDocument.h"
#include "Model/Submodules/PatternDocument.h"
#include <filesystem>
#include <string>
#include <variant>

// One difficulty as the converter left it: three files in one folder. Its YMM and YMP still
// name the audio and the background as the osu! file does, relative to the osu! song folder.
struct ConvertedOsuChart
{
    std::filesystem::path sourceFolder; // The osu! song folder that holds the audio and images.
    std::filesystem::path musicFile, patternFile, effectFile;
    MusicDocument music;
    PatternDocument pattern;
    // Sections whose tempo (below 15 BPM) the converter did not write, so the chart may differ from its osu! map.
    std::size_t slowTempoPoints{};
};

// Where a converted chart goes inside Songs. Working it out changes nothing on disk.
struct OsuPlacement
{
    std::filesystem::path songFolder, musicFile, patternFile, effectFile;
    std::filesystem::path audioName; // File name of the audio beside the YMM.
    // False when a song folder with byte-identical audio already exists, whatever its name: the
    // chart joins it and that song's YMM and audio stay untouched.
    bool newSong{};
    bool chartExists{}; // The chart set folder is already there; nothing would be written.
};

// The Client owns everything between the converter's three files and a playable song folder:
// names, reuse of identical audio, copying audio and background, and safe publication.
//
//   Songs/<first four characters of Title><SHA-256 of the audio, 64 hex digits>/
//       Music/<Title>.<audio extension> and .ymm
//       Chart/<Creator - Version>/<Title> [<Version>].ymp and .yme
//       BG/<background file name>
//   The Title (and then the Version) in file names is shortened with "..." to keep paths within what Windows
//   opens without long-path support (folders 247, files 259 characters); what still does not fit is refused.
// The plan, or why the chart cannot be placed (UTF-8): its audio or background is missing, a path stays too long,
// the folder this song would take holds other audio, or a file system error while looking.
[[nodiscard]] std::variant<OsuPlacement, std::string> PlanOsuPlacement(const std::filesystem::path &songsRoot,
                                                                      const ConvertedOsuChart &chart);

// Holds the Songs import lock, stages every file outside Songs, checks the staged files and
// publishes them. Existing files are never replaced and a failure removes only what this call
// created. Returns the placement, or why the chart was not placed: what PlanOsuPlacement refuses, another
// import holding the lock, an existing chart set, or a different background with the same name (UTF-8). A file
// system or write failure throws std::runtime_error with a UTF-8 message.
[[nodiscard]] std::variant<OsuPlacement, std::string> PlaceConvertedOsuChart(const std::filesystem::path &songsRoot,
                                                                            const ConvertedOsuChart &chart);

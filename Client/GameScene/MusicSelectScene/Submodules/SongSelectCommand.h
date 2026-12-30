#pragma once
#include "GameFlow/SongDeletion.h"
#include "OsuImportSource.h"
#include "Mode/PlayOptions.h"
#include "Records/PlayRecordStore.h"
#include <filesystem>
#include <variant>

// What song select asks its scene to do, with everything the request needs.
struct SongSelectCommand final
{
    struct Back {};
    struct Launch {};
    struct CreateDifficulty {};
    struct ConvertOsu {};
    struct ImportListed { std::vector<ListedOsuChart> charts; }; // Right-click menu: .osu charts of the list.
    struct OpenRecord { PlayRecord record; };                // A record row was clicked.
    struct EditPattern {};                                   // Right-click menu: open the selected difficulty.
    struct DeleteFiles { SongDeletion deletion; };           // The delete was confirmed.
    struct OpenFolder { std::filesystem::path folder; };     // Right-click menu: the song's folder.
    struct ExportAuto { PlayOptions options; };              // Play options: an MP4 of the selected chart's auto play.
    struct CancelExport {};
    struct ShowDifficulty {};                                // The footer: every value of the selected chart.

    using Any = std::variant<Back, Launch, CreateDifficulty, ConvertOsu, ImportListed, OpenRecord, EditPattern,
                             DeleteFiles, OpenFolder, ExportAuto, CancelExport, ShowDifficulty>;
};

#include "App/FolderOpener.h"
#include "GameLog/GameLog.h"
#include "GameFlow/SongDeletion.h"
#include "Utf8/Utf8.h"

#include <Windows.h>
#include <objbase.h>

#include <system_error>
#include <utility>

std::optional<std::filesystem::path> NearestExistingFolder(const std::filesystem::path &folder)
{
    std::error_code error;
    for (std::filesystem::path at = folder; !at.empty(); at = at.parent_path())
    {
        if (std::filesystem::is_directory(at, error))
            return at;
        if (at == at.parent_path())
            break;
    }
    return std::nullopt;
}

void ExplorerFolderOpener::Open(const std::filesystem::path &folder)
{
    if (opening_.exchange(true))
        return;
    // The last open has asked the shell already (opening_ was false), so this join does not wait for long.
    if (thread_.joinable())
        thread_.join();
    thread_ = std::jthread(
        [this, folder]
        {
            {
                // The shell wants a single-threaded apartment on the thread that calls it.
                const auto apartment =
                    PhantomCore::ComApartment::TryEnter(COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
                const auto target = NearestExistingFolder(folder);
                const auto problem = target ? TryOpenFolderInExplorer(*target)
                                            : std::optional<std::string>("No part of the folder exists.");
                if (problem)
                    game_log::Write("open folder " + utf8::PathToUtf8Lossy(folder) + ": " + *problem);
            }
            // The apartment is left before the next open may start.
            opening_.store(false);
        });
}

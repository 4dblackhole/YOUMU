#include "SongSelectRole.h"
#include <utility>

namespace
{
    class GameplaySongSelect final : public ISongSelectRole
    {
      public:
        [[nodiscard]] SongSelectFeatures Features() const noexcept override
        {
            return {.boardName = "YOUMU.SongSelect.Board", .records = true, .playControls = true, .editItem = true,
                    .folders = SongFolders::Screen::Gameplay};
        }
        void Launch(ISongSelectLaunches &launches, GameplayLaunchRequest request) const override
        {
            launches.StartPlay(std::move(request));
        }
        // The game's song select hands its song back to the title.
        [[nodiscard]] bool KeepsMusicOnBack() const noexcept override { return true; }
    };

    class EditorSongSelect final : public ISongSelectRole
    {
      public:
        // It opens a difficulty with a click, so its right-click menu has no Edit.
        [[nodiscard]] SongSelectFeatures Features() const noexcept override
        {
            return {.boardName = "YOUMU.EditorSongSelect.Board", .chartAdding = true, .folders = SongFolders::Screen::Editor};
        }
        void Launch(ISongSelectLaunches &launches, GameplayLaunchRequest request) const override
        {
            launches.StartEditor(std::move(request));
        }
        // The editor's own song library stops.
        [[nodiscard]] bool KeepsMusicOnBack() const noexcept override { return false; }
    };
} // namespace

std::unique_ptr<const ISongSelectRole> CreateSongSelectRole(const SongSelectPurpose purpose)
{
    if (purpose == SongSelectPurpose::Editor)
        return std::make_unique<EditorSongSelect>();
    return std::make_unique<GameplaySongSelect>();
}

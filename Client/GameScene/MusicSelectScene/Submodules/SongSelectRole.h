#pragma once
#include "App/SongFolders.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include "SongSelectPurpose.h"
#include <memory>
#include <string_view>

// The launches song select can start for its selected chart. MusicSelectScene carries them out.
class ISongSelectLaunches
{
  public:
    virtual ~ISongSelectLaunches() = default;
    virtual void StartPlay(GameplayLaunchRequest request) = 0;
    virtual void StartEditor(GameplayLaunchRequest request) = 0;
};

// Which parts a song select has.
struct SongSelectFeatures
{
    std::string_view boardName; // A literal.
    bool records{};             // The record column and its filter.
    bool playControls{};        // The mode selector and Play options.
    bool editItem{};            // Edit in the right-click menu.
    bool chartAdding{};         // The osu! import button and panel, and the + of each song card.
    SongFolders::Screen folders{}; // Whose choice of Songs folder it shows and changes.
};

// What differs between the song select that plays and the editor's. Each kind is one class.
class ISongSelectRole
{
  public:
    virtual ~ISongSelectRole() = default;
    [[nodiscard]] virtual SongSelectFeatures Features() const noexcept = 0;
    // What GO does with the selected chart.
    virtual void Launch(ISongSelectLaunches &launches, GameplayLaunchRequest request) const = 0;
    // Whether the song keeps playing when Back returns to the title.
    [[nodiscard]] virtual bool KeepsMusicOnBack() const noexcept = 0;
};

[[nodiscard]] std::unique_ptr<const ISongSelectRole> CreateSongSelectRole(SongSelectPurpose purpose);

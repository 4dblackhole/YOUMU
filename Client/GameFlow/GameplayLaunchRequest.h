#pragma once

#include "App/AudioVolumes.h"
#include "App/ControlKeys.h"
#include "App/MusicLoading.h"
#include "Catalog/SongCatalog.h"
#include "Catalog/SongLayout.h"
#include "Mode/PlayOptions.h"
#include "Common/RhythmTypes.h"
#include "Records/ChartSighting.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class IGameplayTimingProbe;

// Value snapshot for one scene entry. Shared transfer is encapsulated by
// GameplayLaunchStore; an active session owns its copy.
struct GameplayLaunchRequest
{
    std::filesystem::path patternPath;
    std::optional<std::filesystem::path> effectPath;
    // The background sound, started at timer 0; none for a song without one.
    std::optional<std::filesystem::path> musicPath;
    std::string mode;
    // Display values decoded from the same catalog selection as the paths.
    // Result/retry uses this snapshot rather than reopening metadata files.
    std::wstring songTitle;
    std::wstring patternCreator;
    // The chart's difficulty as song select showed it, at the Accelerate of playOptions; none for a chart without one.
    std::optional<double> difficulty;
    // Freeze settings for this attempt, including a Result retry.
    std::int32_t globalOffsetMs{};
    // This pattern's local offset when the attempt was entered (LocalOffsetStore); added to the global one.
    std::int32_t localOffsetMs{};
    AudioVolumes volumes;
    // How the music is loaded, as saved when the request was made.
    MusicLoading musicLoading{MusicLoading::WholeFile};
    std::map<std::string, std::vector<std::uint16_t>> inputKeys;
    std::uint16_t restartKey{DefaultRestartKey}; // Held for half a second to restart the attempt.
    std::uint16_t skipKey{DefaultSkipKey};       // Skips to two seconds before a late first note.
    int keyBeamOpacity{100}; // Percent applied to the lane key beam of every mode.
    int backgroundBrightness{100}; // Percent of the background image's brightness (0 = black).
    std::wstring songArtist;
    std::filesystem::path songsRoot;
    std::optional<std::filesystem::path> backgroundPath; // The chart's BG; none for a chart without one.
    double backgroundOffsetX{}, backgroundOffsetY{};

    PlayOptions playOptions;
    std::wstring patternTitle;
    // Editor only: create a difficulty for this song; patternPath stays empty until Create.
    // Shared, not copied: the entry never changes, and every copy of the request (each Snapshot) points at it
    // instead of copying its pattern list.
    std::shared_ptr<const SongCatalogEntry> editorNewDifficulty;
    // Measurement only (Tests/Presentation/GameplayTimingProbe.cpp): a non-owning observer of
    // the clock anchors, clock reads and immediate cues. The game never sets it. The measurement's
    // results own the probe and outlive the client that runs the session.
    // style-allow(raw-pointer-member): ClientLogic: no engine dependency
    IGameplayTimingProbe *timingProbe{};
    // Whether the loading screen holds the start (LoadingStartWait: the idle second, the pointer on the play settings
    // plate). Only the hidden stress route turns it off: its window can open under the pointer, which would keep
    // every attempt on the loading screen.
    bool loadingStartWait{true};
    // The pattern's chart version as the song list read it (ChartVersionOf); empty when it is not known.
    std::string chartVersion;

    // The song folder this request works in (SongLayout): the pattern's own, or the song a
    // new difficulty will be created in. Empty when the files are outside a song folder.
    [[nodiscard]] std::optional<std::filesystem::path> SongFolder() const
    {
        return editorNewDifficulty ? SongLayout::SongFolderOfMusic(editorNewDifficulty->metadataPath)
                                   : SongLayout::SongFolderOfPattern(patternPath);
    }

    // What finds this chart's local offset.
    [[nodiscard]] ChartSighting Chart() const
    {
        return {patternPath, chartVersion};
    }

    // The offset compiled into the session's note and effect times.
    [[nodiscard]] RhythmDuration CompiledOffset() const noexcept
    {
        return RhythmDuration{(static_cast<std::int64_t>(globalOffsetMs) + localOffsetMs) * 1000};
    }

    [[nodiscard]] bool IsValid() const noexcept
    {
        return !patternPath.empty();
    }

    void Clear() noexcept
    {
        patternPath.clear();
        chartVersion.clear();
        effectPath.reset();
        musicPath.reset();
        mode.clear();
        songTitle.clear();
        patternCreator.clear();
        difficulty.reset();
        patternTitle.clear();
        editorNewDifficulty.reset();
        timingProbe = nullptr;
        loadingStartWait = true;
        globalOffsetMs = 0;
        localOffsetMs = 0;
        volumes = {};
        musicLoading = MusicLoading::WholeFile;
        playOptions = {};
        inputKeys.clear();
        restartKey = DefaultRestartKey;
        skipKey = DefaultSkipKey;
        keyBeamOpacity = 100;
        backgroundBrightness = 100;
        songArtist.clear();
        songsRoot.clear();
        backgroundPath.reset();
        backgroundOffsetX = backgroundOffsetY = 0;
    }
};

// The launch of a catalog song's chart: its pattern, effect file, music (none for a song without one) and mode. Song
// select, the stress route and the editor smoke make their requests here and add their own settings.
[[nodiscard]] inline GameplayLaunchRequest LaunchRequestOf(const SongCatalogEntry &song,
                                                           const SongCatalogPattern &pattern)
{
    GameplayLaunchRequest request;
    request.patternPath = pattern.patternPath;
    request.chartVersion = ChartVersionOf(pattern).value_or(std::string{});
    request.effectPath = pattern.effectPath;
    request.musicPath = AudioPathOf(song);
    request.mode = pattern.pattern.mode;
    request.difficulty = pattern.calculatedDifficulty;
    return request;
}

#pragma once
#include "PhantomCore.h"
#include "App/OptionSettings.h"
#include "Catalog/SongsFolderStamp.h"
#include "Difficulty/SongDifficulties.h"
#include <cstdint>
#include <optional>
#include "GameScene/MusicSelectScene/Submodules/SongCatalogLoader.h"
#include "GameScene/MusicSelectScene/Submodules/SongPreviewController.h"
#include "GameScene/MusicSelectScene/Submodules/SongSelectionState.h"
#include "Presentation/SeenRevisions.h"
#include <filesystem>
#include <random>
#include <vector>

// The song list, its selection (search, filter, sort, folder, song and pattern) and the song
// being heard. The game owns one that the title player and the game song select share, so a
// song keeps playing and stays selected between them; editor song select keeps its own.
// Whichever screen is active polls it, so the catalog and the audio advance on either.
class SongLibrary final
{
  public:
    // How the screen polling the library plays the focused song. The title moves on to the next song when one
    // ends; song select repeats it, resumes it when paused and keeps it as the title's song.
    struct Screen
    {
        bool choosesTrack{};
        bool resumesTrack{};
        // The song starts and repeats at the selected chart's preview position (the title plays from the beginning).
        bool startsAtPreview{};
        SongPreviewController::EndBehavior atEnd{};

        static const Screen Title;
        static const Screen SongSelect;
    };

    // The playback manager, the options, the workers and the difficulties belong to the game client, which declares them
    // before its libraries, so they outlive every library. assets is read only here (the Collections folder, and the play records
    // each scan brings up to date).
    SongLibrary(PhantomCore::AudioPlaybackManager &playback, OptionSettings &options,
                const BuiltInAssets &assets, ChartLoadWorkers &workers, ChartDifficulties &difficulties,
                SongFolders::Screen folders);
    SongLibrary(const SongLibrary &) = delete;
    SongLibrary &operator=(const SongLibrary &) = delete;

    // The first call, from whichever screen opens first, starts scanning the Songs folder.
    void Initialize(PhantomCore::AudioSystem &audio);
    void LoadFavorites();
    // Scans the Songs folders again, the shown one first. The current list and selection stay while fresh entries
    // replace them; the songs of a folder that is no longer the player's leave the list at once.
    // Returns false when the same folders are already being scanned; that scan may have missed the newest change, so the
    // folders are checked again after it (CheckSongsFolder).
    bool RefreshCatalog();
    // Songs changed outside the game (Explorer): asks for a look at the Songs folder. Screens ask on entry and when
    // the window comes back in front; the request waits (a scan or another listing running, an import busy) until
    // PollSongsFolderCheck can answer it. Nothing before Initialize.
    void CheckSongsFolder();
    // Each frame a screen may scan: lists the Songs folder on a worker for the waiting requests (SongsFolderStamp:
    // song folders, Music and chart set files, no file opened), so the frame does not wait. A listing that answers
    // every request made before it began and differs from the one the last scan began with (a song, chart set or
    // catalog file added, removed, renamed or rewritten) starts a scan; a listing older than a newer request is
    // listed again. Returns whether a scan started.
    bool PollSongsFolderCheck();
    // Whether a request still waits for its answer or a listing runs.
    [[nodiscard]] bool CheckingSongsFolder() const noexcept
    {
        return answeredChecks_ != requestedChecks_ || catalogLoader_.Checking();
    }
    // The options name other Songs folders than the last scan had; their order does not matter. The screens ask every
    // Update: the folders are looked at again only after an option changed (OptionSettings::Revision).
    [[nodiscard]] bool SongsRootsChanged();
    // Song select measures the difficulty of the listed charts while it is shown: from EnterDifficulties, which also
    // makes every shown number again (list the songs after it), to LeaveDifficulties.
    void EnterDifficulties();
    void LeaveDifficulties() noexcept;
    // Each frame of song select: follows the options and what was measured. measures: nothing is about to start.
    [[nodiscard]] SongDifficulties::Change UpdateDifficulties(double deltaSeconds, bool measures);
    [[nodiscard]] SongDifficulties &Difficulties() noexcept { return difficulties_; }
    // Publishes scanned songs. Returns true when the list changed.
    bool PollCatalog();
    // The title starts on a random song of the playlist the first time one is available.
    void ChooseTitleTrack();
    // Next or previous song of the playlist (song select's visible list), wrapping at either end.
    void StepTrack(int delta);
    // After three seconds the previous-song key restarts the current song instead.
    void PreviousTrack();
    // Where screen starts and repeats the song: the selected chart's preview position, or 0.
    [[nodiscard]] std::uint64_t StartFor(Screen screen) const noexcept;
    // A screen's first frame: its start applies before any player button, ahead of UpdatePlayback.
    void SyncStart(Screen screen) noexcept;
    // Keeps the focused song audible and advances it; at its end the title steps to the next song.
    void UpdatePlayback(double deltaSeconds, Screen screen);
    // Leaving for loading, play, results or the editor silences the song but keeps it selected.
    void ReleaseAudio() noexcept;
    // Before song files are deleted: ReleaseAudio, and the audio files the song played from are closed on return.
    void CloseSongFiles();
    void Shutdown() noexcept;

    [[nodiscard]] const SongCatalogEntry *FocusedSong() const noexcept;
    [[nodiscard]] SongSelectionState &Selection() noexcept { return selection_; }
    [[nodiscard]] const SongSelectionState &Selection() const noexcept { return selection_; }
    [[nodiscard]] SongPreviewController &Player() noexcept { return player_; }
    [[nodiscard]] const SongPreviewController &Player() const noexcept { return player_; }

  private:
    // What the options make of a chart's difficulty now.
    [[nodiscard]] DifficultyView CurrentDifficultyView() const;
    // Which songs of the visible list have a background sound to play.
    [[nodiscard]] std::vector<bool> AudibleSongs() const;
    // Lists the songs of the folder the options show, looked up as in SongsRootsChanged. Whether that is another one than
    // before.
    bool FollowShownFolder();
    // After a scan that lists .osu charts: a Songs folder with nothing but osu! songs is marked as osu!'s, and one that
    // has a song of the game's own is not (SongFolders::SetOsu). A folder that listed nothing keeps its mark.
    void MarkOsuFolders();
    // After a scan: a song heard whose audio is no longer in the catalog (its files went) stops.
    void StopVanishedTrack();
    PhantomCore::Borrowed<OptionSettings> options_; // Only MarkOsuFolders changes them.
    SongSelectionState selection_;
    SongDifficulties difficulties_; // Borrows selection_, declared before it.
    SongPreviewController player_;
    SongCatalogLoader catalogLoader_;
    const SongFolders::Screen folders_; // Whose choice of folder the list follows.
    std::vector<std::filesystem::path> catalogRoots_; // Of the last scan, sorted.
    // The option revisions at which the folders and the shown one were last looked at, and what the first look found.
    SeenRevisions<1> rootsSeen_, shownSeen_;
    bool rootsChanged_{};
    // The Songs folders as the last finished scan began reading them; none before the first one.
    std::optional<SongCatalogLoader::FolderStamps> catalogStamps_;
    // Requests counted as they come (CheckSongsFolder); the count the running or last listing began for; the count
    // answered. A listing answers only when no request came after it began.
    std::uint64_t requestedChecks_{}, listedChecks_{}, answeredChecks_{};
    std::mt19937 random_{std::random_device{}()};
    bool initialized_{};
    // Set once a song was picked for the title or heard in song select; a new Songs folder clears it.
    bool trackChosen_{};

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

inline constexpr SongLibrary::Screen SongLibrary::Screen::Title{
    .choosesTrack = false, .resumesTrack = false, .startsAtPreview = false,
    .atEnd = SongPreviewController::EndBehavior::Report};
inline constexpr SongLibrary::Screen SongLibrary::Screen::SongSelect{
    .choosesTrack = true, .resumesTrack = true, .startsAtPreview = true,
    .atEnd = SongPreviewController::EndBehavior::Repeat};

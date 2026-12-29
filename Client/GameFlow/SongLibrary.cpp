#include "SongLibrary.h"
#include "App/GameDataPaths.h"
#include "App/TaikoSettings.h"
#include "YOUMUAssets.h"
#include <algorithm>
#include <map>

using namespace PhantomCore;

SongLibrary::SongLibrary(AudioPlaybackManager &playback, OptionSettings &options, const BuiltInAssets &assets,
                         ChartLoadWorkers &workers, ChartDifficulties &difficulties, const SongFolders::Screen folders)
    : options_(options), difficulties_(difficulties, selection_), player_(playback),
      catalogLoader_(workers, SongCatalogLoader::ChartFiles{PlayRecordDatabasePath(assets.ExecutableDirectory()),
                                                           LocalOffsetFilePath(assets.ExecutableDirectory())},
                     folders == SongFolders::Screen::Editor ? SongCatalogLoader::Songs::Youmu
                                                            : SongCatalogLoader::Songs::YoumuAndOsu),
      folders_(folders)
{
    // Collections sit in the Asset folder to be shared; favorites.json beside Option.ini is the old file.
    selection_.UseFavorites(SongFavorites{assets.UserAssetRoot() / L"Collections", options.Path().parent_path() / L"favorites.json"});
}

void SongLibrary::Initialize(AudioSystem &audio)
{
    if (initialized_)
        return;
    initialized_ = true;
    player_.Initialize(audio);
    player_.SetLoading(options_->Values().musicLoading);
    LoadFavorites();
    static_cast<void>(FollowShownFolder());
    RefreshCatalog();
}

void SongLibrary::LoadFavorites()
{
    static_cast<void>(selection_.LoadFavorites());
}

bool SongLibrary::RefreshCatalog()
{
    auto roots = options_->SongsRoots();
    auto sorted = SongCatalogLoader::Sorted(roots);
    // The folder on screen is listed first.
    if (const auto shown = options_->ShownSongsRoot(folders_))
        std::ranges::stable_partition(roots, [&shown](const auto &root) { return root == *shown; });
    if (!catalogLoader_.Refresh(std::move(roots)))
    {
        // The running scan may have read Songs before what this call is about (a deleted or imported song).
        CheckSongsFolder();
        return false;
    }
    selection_.SetCatalogLoading(true);
    rootsChanged_ = false;
    if (sorted == catalogRoots_)
        return true;
    catalogRoots_ = std::move(sorted);
    selection_.KeepSongFolders(catalogRoots_);
    StopVanishedTrack();
    return true;
}

bool SongLibrary::SongsRootsChanged()
{
    if (rootsSeen_.TakeChanged({options_->Revision()}))
        rootsChanged_ = catalogRoots_ != SongCatalogLoader::Sorted(options_->SongsRoots());
    return rootsChanged_;
}

bool SongLibrary::FollowShownFolder()
{
    if (!shownSeen_.TakeChanged({options_->Revision()}))
        return false;
    auto shown = options_->ShownSongsRoot(folders_);
    if (shown == selection_.SongFolder())
        return false;
    selection_.ShowSongFolder(std::move(shown));
    return true;
}

bool SongLibrary::PollCatalog()
{
    bool changed = FollowShownFolder();
    if (auto entries = catalogLoader_.PollProgress(); !entries.empty())
    {
        difficulties_.Fill(entries);
        selection_.MergeCatalogProgress(std::move(entries));
        changed = true;
    }
    if (auto catalog = catalogLoader_.Poll())
    {
        // The song keeps playing: the player follows its audio path, not a catalog index.
        difficulties_.Fill(catalog->songs);
        selection_.FinishCatalog(std::move(*catalog));
        difficulties_.CatalogFinished();
        catalogStamps_ = catalogLoader_.TakeScanStamps();
        MarkOsuFolders();
        StopVanishedTrack();
        selection_.ClearLaunchError();
        const bool noSongs = selection_.Catalog().songs.empty();
        if (noSongs && !selection_.Catalog().diagnostics.empty())
            selection_.SetLaunchError(SongSelectionState::LaunchErrorKind::Catalog,
                                      selection_.Catalog().diagnostics.front().message);
        changed = true;
    }
    return changed;
}

void SongLibrary::MarkOsuFolders()
{
    if (folders_ == SongFolders::Screen::Editor)
        return; // Its scans list no .osu chart.
    struct Found
    {
        bool own{}, osu{};
    };
    std::map<std::filesystem::path, Found> found;
    for (const auto &song : selection_.Catalog().songs)
    {
        auto &folder = found[song.songsRoot];
        (song.osu ? folder.osu : folder.own) = true;
    }
    auto values = options_->Values();
    const auto roots = options_->SongsRoots();
    for (std::size_t index = 0; index < roots.size(); ++index)
        if (const auto songs = found.find(roots[index]); songs != found.end())
            values.songFolders.SetOsu(index, !songs->second.own, options_->SongPlaces());
    if (values.songFolders == options_->Values().songFolders)
        return;
    if (const auto refused = options_->Save(values))
        game_log::Write("osu! folders: " + *refused);
}

DifficultyView SongLibrary::CurrentDifficultyView() const
{
    const auto &values = options_->Values();
    return {values.difficultyScale, values.difficultyGoal, TaikoDifficultyBasis(values),
            DifficultyStrokesFor(selection_.CurrentPlayOptions())};
}

void SongLibrary::EnterDifficulties()
{
    difficulties_.Enter(CurrentDifficultyView());
}

void SongLibrary::LeaveDifficulties() noexcept
{
    difficulties_.Leave();
}

SongDifficulties::Change SongLibrary::UpdateDifficulties(const double deltaSeconds, const bool measures)
{
    const auto change = difficulties_.Update(CurrentDifficultyView(), deltaSeconds, measures);
    if (const auto problem = difficulties_.TakeProblem())
        game_log::Write("difficulty: " + *problem);
    return change;
}

void SongLibrary::CheckSongsFolder()
{
    // Before the first screen's Initialize nothing was scanned; that Initialize starts the first scan.
    if (initialized_)
        ++requestedChecks_;
}

bool SongLibrary::PollSongsFolderCheck()
{
    // A listing that began before the newest request (the player went to Explorer or the editor meanwhile) may miss
    // what changed: it answers nothing and another listing follows. One that ran during a scan waits for it too.
    if (const auto stamps = catalogLoader_.PollCheck())
    {
        const bool current = listedChecks_ == requestedChecks_;
        if (current && !catalogLoader_.Scanning() && !SongsRootsChanged())
        {
            answeredChecks_ = listedChecks_;
            return catalogStamps_ != stamps && RefreshCatalog();
        }
    }
    // A scan reads the folder as it begins; a request made while it runs is listed once it is done, so a change in
    // the middle of a long first scan is still seen. Another Songs folder is scanned by the screens at once.
    const bool waiting = answeredChecks_ != requestedChecks_;
    const bool free = !catalogLoader_.Checking() && !catalogLoader_.Scanning();
    if (waiting && free && !SongsRootsChanged())
    {
        listedChecks_ = requestedChecks_;
        catalogLoader_.StartCheck(options_->SongsRoots());
    }
    return false;
}

void SongLibrary::StopVanishedTrack()
{
    const auto &track = player_.CurrentTrack();
    if (!track)
        return;
    const auto &songs = selection_.Catalog().songs;
    if (std::ranges::any_of(songs, [&track](const SongCatalogEntry &song) { return song.audioPath == *track; }))
        return;
    player_.StopPreviewAudio();
    // The title picks another song; song select plays the focused one again.
    trackChosen_ = false;
}

void SongLibrary::ChooseTitleTrack()
{
    if (trackChosen_ || selection_.VisibleSongs().empty())
        return;
    trackChosen_ = true;
    // A song without a background sound has nothing to play here.
    const auto audible = AudibleSongs();
    const auto audibleCount = std::ranges::count(audible, true);
    if (audibleCount == 0)
        return;
    // Steps that many sounding songs on from the last place of the list.
    std::uniform_int_distribution<std::ptrdiff_t> choice(1, audibleCount);
    std::size_t position = audible.size() - 1;
    for (auto steps = choice(random_); steps > 0; --steps)
        position = StepAudiblePlaylist(audible, position, 1).value_or(position);
    selection_.SelectVisibleSong(position);
}

std::vector<bool> SongLibrary::AudibleSongs() const
{
    std::vector<bool> audible;
    audible.reserve(selection_.VisibleSongs().size());
    for (const auto index : selection_.VisibleSongs())
        audible.push_back(!selection_.Catalog().songs[index].audioPath.empty());
    return audible;
}

void SongLibrary::StepTrack(const int delta)
{
    // Songs without a background sound are passed over; when no song has one, nothing moves.
    const auto next = StepAudiblePlaylist(AudibleSongs(), selection_.FocusedPosition(), delta);
    if (!next)
        return;
    selection_.SelectVisibleSong(*next);
    const auto *song = FocusedSong();
    if (song == nullptr)
        return;
    // A one-song playlist, or two songs sharing a file, start the same audio over.
    if (song->audioPath == player_.CurrentTrack())
        player_.RestartTrack();
    else
        player_.SyncTrack(AudioPathOf(*song), true, 0);
}

void SongLibrary::PreviousTrack()
{
    if (player_.State().PreviousRestartsTrack())
    {
        player_.RestartTrack();
        return;
    }
    StepTrack(-1);
}

std::uint64_t SongLibrary::StartFor(const Screen screen) const noexcept
{
    const SongCatalogPattern *pattern = selection_.SelectedPattern();
    const bool previewed = screen.startsAtPreview && pattern != nullptr;
    return previewed ? PreviewStartMicroseconds(pattern->pattern.previewMilliseconds) : 0;
}

void SongLibrary::SyncStart(const Screen screen) noexcept
{
    player_.SetStartPosition(StartFor(screen));
}

void SongLibrary::UpdatePlayback(const double deltaSeconds, const Screen screen)
{
    const auto *song = FocusedSong();
    if (screen.choosesTrack && song != nullptr)
        trackChosen_ = true;
    player_.SetVolumeScale(options_->Values().volumes.Music());
    player_.SetLoading(options_->Values().musicLoading);
    player_.SyncTrack(song != nullptr ? AudioPathOf(*song) : std::nullopt, screen.resumesTrack,
                      StartFor(screen));
    if (player_.UpdatePreviewAudio(deltaSeconds, screen.atEnd))
        StepTrack(1);
}

void SongLibrary::ReleaseAudio() noexcept
{
    player_.ReleaseAudio();
}

void SongLibrary::CloseSongFiles()
{
    player_.CloseAudioFiles();
}

void SongLibrary::Shutdown() noexcept
{
    difficulties_.Leave();
    catalogLoader_.Cancel();
    player_.Shutdown();
    selection_.DropSongs();
    // The preview let the audio system go and the songs are dropped: a later Initialize starts over (borrows the
    // audio system, loads favorites and the catalog again).
    initialized_ = false;
}

const SongCatalogEntry *SongLibrary::FocusedSong() const noexcept
{
    return selection_.FocusedSong();
}

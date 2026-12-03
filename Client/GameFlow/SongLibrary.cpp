#include "SongLibrary.h"
#include "Catalog/SongLayout.h"
#include "YOUMUAssets.h"
#include <algorithm>

using namespace PhantomCore;

SongLibrary::SongLibrary(AudioPlaybackManager &playback, const OptionSettings &options, const BuiltInAssets &assets,
                         ChartLoadWorkers &workers)
    : options_(options), player_(playback), catalogLoader_(workers)
{
    // Collections sit in the Asset folder to be shared; favorites.json beside Option.ini is the old file.
    selection_.favorites_ = SongFavorites{assets.UserAssetRoot() / L"Collections", options.Path().parent_path() / L"favorites.json"};
}

void SongLibrary::Initialize(AudioSystem &audio)
{
    if (initialized_)
        return;
    initialized_ = true;
    player_.Initialize(audio);
    player_.SetLoading(options_.Values().musicLoading);
    LoadFavorites();
    RefreshCatalog();
}

void SongLibrary::LoadFavorites()
{
    std::string error;
    static_cast<void>(selection_.favorites_.Load(error));
}

bool SongLibrary::RefreshCatalog()
{
    const auto root = options_.SongsRoot();
    if (!catalogLoader_.Refresh(root))
        return false;
    selection_.catalogLoading_ = true;
    if (root == catalogRoot_)
        return true;
    catalogRoot_ = root;
    player_.StopPreviewAudio();
    trackChosen_ = false;
    selection_.catalog_ = {};
    selection_.RebuildVisibleSongs();
    return true;
}

bool SongLibrary::SongsRootChanged() const
{
    return catalogRoot_ != options_.SongsRoot();
}

bool SongLibrary::PollCatalog()
{
    bool changed = false;
    if (auto entries = catalogLoader_.PollProgress(); !entries.empty())
    {
        selection_.MergeCatalogProgress(std::move(entries));
        changed = true;
    }
    if (auto catalog = catalogLoader_.Poll())
    {
        // The song keeps playing: the player follows its audio path, not a catalog index.
        selection_.FinishCatalog(std::move(*catalog));
        selection_.ClearLaunchError();
        const bool noSongs = selection_.catalog_.songs.empty();
        if (noSongs && !selection_.catalog_.diagnostics.empty())
            selection_.SetLaunchError(SongSelectionState::LaunchErrorKind::Catalog,
                                      selection_.catalog_.diagnostics.front().message);
        changed = true;
    }
    return changed;
}

void SongLibrary::ChooseTitleTrack()
{
    if (trackChosen_ || selection_.visibleSongIndices_.empty())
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
    audible.reserve(selection_.visibleSongIndices_.size());
    for (const auto index : selection_.visibleSongIndices_)
        audible.push_back(!selection_.catalog_.songs[index].audioPath.empty());
    return audible;
}

void SongLibrary::StepTrack(const int delta)
{
    // Songs without a background sound are passed over; when no song has one, nothing moves.
    const auto next = StepAudiblePlaylist(AudibleSongs(), selection_.focusedSongPosition_, delta);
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
        player_.SyncTrack(song->audioPath, true);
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

void SongLibrary::UpdatePlayback(const double deltaSeconds, const Screen screen)
{
    const auto *song = FocusedSong();
    if (screen.choosesTrack && song != nullptr)
        trackChosen_ = true;
    player_.SetVolumeScale(options_.Values().volumes.Music());
    player_.SetLoading(options_.Values().musicLoading);
    player_.SyncTrack(song != nullptr ? song->audioPath : std::filesystem::path{}, screen.resumesTrack);
    if (player_.UpdatePreviewAudio(deltaSeconds, screen.atEnd))
        StepTrack(1);
}

void SongLibrary::ReleaseAudio() noexcept
{
    player_.ReleaseAudio();
}

void SongLibrary::Shutdown() noexcept
{
    catalogLoader_.Cancel();
    player_.Shutdown();
    selection_.catalog_ = {};
    selection_.visibleSongIndices_.clear();
    selection_.focusedSongPosition_ = 0;
}

const SongCatalogEntry *SongLibrary::FocusedSong() const noexcept
{
    const auto position = selection_.focusedSongPosition_;
    if (position >= selection_.visibleSongIndices_.size())
        return nullptr;
    const auto index = selection_.visibleSongIndices_[position];
    return index < selection_.catalog_.songs.size() ? &selection_.catalog_.songs[index] : nullptr;
}

std::filesystem::path SongLibrary::FocusedArtwork() const
{
    const auto *song = FocusedSong();
    if (song == nullptr || song->patterns.empty())
        return {};
    const auto index = selection_.selectedPatternIndex_ < song->patterns.size() ? selection_.selectedPatternIndex_ : 0;
    const auto &pattern = song->patterns[index];
    return SongLayout::BackgroundPathOfPattern(pattern.patternPath, pattern.pattern.backgroundFile)
        .value_or(std::filesystem::path{});
}

#include "YOUMULogoScene.h"
#include "GameFlow/SongLibrary.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "GameScene/MusicSelectScene/Submodules/SongSelectionText.h"
#include <cmath>
#include <stdexcept>

using namespace PhantomCore;

namespace
{
    // The chart whose BG is the title's artwork: the selected one, or else the first. SongLibrary::FocusedArtwork
    // builds the path from the same chart. Null for a song without charts.
    const SongCatalogPattern *ArtworkChart(const SongCatalogEntry &song, const std::size_t selected) noexcept
    {
        if (song.patterns.empty())
            return nullptr;
        return &song.patterns[selected < song.patterns.size() ? selected : 0];
    }
} // namespace

YOUMULogoScene::YOUMULogoScene(ScreenVisual2DManager &visuals,
                                         TextCatalog &texts,
                                         OptionSettings &options,
                                         SkinSetSelection &skin,
                                         const UiFonts &fonts,
                                         SongLibrary &library)
    : library_(library), options_(options), view_(visuals, texts, options, skin, fonts)
{
}
YOUMULogoScene::~YOUMULogoScene() = default;
void YOUMULogoScene::Initialize(const EngineServices &services)
{
    // The first title entry starts scanning the Songs folder.
    library_.Initialize(services.audio);
    view_.Initialize(services);
}
void YOUMULogoScene::BeginScene()
{
    keepPlaybackOnExit_ = false;
    view_.BeginScene();
    ShowPlayer();
}
void YOUMULogoScene::EndScene() noexcept
{
    if (!keepPlaybackOnExit_)
        library_.ReleaseAudio();
    keepPlaybackOnExit_ = false;
    view_.EndScene();
}
void YOUMULogoScene::Update(const UpdateContext &context,
                                 SceneManager &scenes)
{
    if (library_.SongsRootChanged())
        library_.RefreshCatalog();
    library_.PollCatalog();
    library_.ChooseTitleTrack();
    ShowPlayer();
    const auto command = view_.Update(context.input, context.deltaSeconds);
    if (command.player)
        ApplyPlayerRequest(*command.player);
    library_.UpdatePlayback(context.deltaSeconds, SongLibrary::Screen::Title);
    ShowPlayer();
    if (command.menu)
        RunMenuItem(*command.menu, scenes);
}

void YOUMULogoScene::ApplyPlayerRequest(const TitlePlayerRequest &request)
{
    auto &player = library_.Player();
    switch (request.action)
    {
    case TitlePlayerAction::TogglePlay:
        player.TogglePlay();
        break;
    case TitlePlayerAction::Stop:
        player.Stop();
        break;
    case TitlePlayerAction::Next:
        library_.StepTrack(1);
        break;
    case TitlePlayerAction::Previous:
        library_.PreviousTrack();
        break;
    case TitlePlayerAction::Seek:
        if (const auto duration = player.State().DurationMicroseconds())
            player.Seek(static_cast<std::uint64_t>(std::llround(static_cast<double>(request.seekRatio) *
                                                                static_cast<double>(*duration))));
        break;
    }
}

bool YOUMULogoScene::PlayerTextSource::Matches(const SongCatalogEntry &song, const TextNotation shown) const noexcept
{
    const auto &music = song.music;
    if (notation != shown || metadataPath != song.metadataPath)
        return false;
    if (romanizedName != music.romanizedName || romanizedArtist != music.romanizedArtist)
        return false;
    return names == music.names && artists == music.artists;
}

bool YOUMULogoScene::ArtworkSource::Matches(const SongCatalogPattern &chart) const noexcept
{
    // The spelling, not path equivalence: the artwork path is built from these exact strings.
    return patternPath.native() == chart.patternPath.native() &&
           backgroundFile.native() == chart.pattern.backgroundFile.native();
}

void YOUMULogoScene::ShowPlayer()
{
    const auto *song = library_.FocusedSong();
    if (song == nullptr)
    {
        player_ = {};
        playerText_.reset();
        artworkSource_.reset();
        view_.SetPlayer(player_);
        return;
    }
    const auto notation = options_.Values().notation;
    if (!playerText_ || !playerText_->Matches(*song, notation))
    {
        auto title = song_select::SongTitle(*song, notation);
        auto artist = song_select::SongArtist(*song, notation);
        player_.song = TitlePlayerSong{std::move(title), std::move(artist), {}};
        playerText_ = PlayerTextSource{song->metadataPath, song->music.romanizedName, song->music.romanizedArtist,
                                       song->music.names, song->music.artists, notation};
        artworkSource_.reset(); // player_.song was replaced without its artwork.
    }
    ShowArtwork(*song);
    const auto &state = library_.Player().State();
    player_.playback = {state.IsPlaying(), state.PositionMicroseconds(), state.DurationMicroseconds()};
    view_.SetPlayer(player_);
}

void YOUMULogoScene::ShowArtwork(const SongCatalogEntry &song)
{
    const auto *chart = ArtworkChart(song, library_.Selection().selectedPatternIndex_);
    if (chart == nullptr)
    {
        player_.song->artwork.clear();
        artworkSource_.reset();
        return;
    }
    if (artworkSource_ && artworkSource_->Matches(*chart))
        return;
    player_.song->artwork = library_.FocusedArtwork();
    artworkSource_ = ArtworkSource{chart->patternPath, chart->pattern.backgroundFile};
}

void YOUMULogoScene::RunMenuItem(const std::size_t index, SceneManager &scenes)
{
    constexpr std::size_t GameStartIndex = 0, EditorIndex = 1, OptionIndex = 2, ExitIndex = 3;

    if (index == GameStartIndex)
    {
        // The song heard here stays selected and audible in song select.
        keepPlaybackOnExit_ = true;
        if (!scenes.ChangeScene(LobbySceneId))
        {
            throw std::runtime_error("Failed to enter the song select Scene.");
        }
        return;
    }
    if (index == EditorIndex)
    {
        if (!scenes.ChangeScene(EditorSongSelectSceneId))
        {
            throw std::runtime_error("Failed to enter the editor song-select Scene.");
        }
        return;
    }
    if (index == OptionIndex)
    {
        return;
    }
    if (index == ExitIndex)
    {
        scenes.Quit();
    }
}
void YOUMULogoScene::Render(const RenderContext &)
{
}
void YOUMULogoScene::OnResize(std::uint32_t width, std::uint32_t height)
{
    view_.OnResize(width, height);
}
void YOUMULogoScene::Shutdown() noexcept
{
    library_.Shutdown();
    view_.Shutdown();
}

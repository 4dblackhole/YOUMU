#include "Diagnostics/StressDriver.h"
#include "Catalog/SongCatalog.h"
#include "Diagnostics/GameLog.h"
#include "EditorScene/EditorScene.h"
#include "EditorScene/Submodules/EditorWorkspace.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "GameScene/RhythmTestScene/RhythmTestScene.h"
#include "Mode/PlayGameModeFactory.h"
#include <format>
#include <stdexcept>
#include <utility>

using namespace PhantomCore;

namespace
{
    // How long each Scene stays before the driver moves on: long enough for the play Scene to load and start
    // its clock, short enough for thousands of cycles in a soak.
    constexpr double PlaySeconds = 1.5;
    constexpr double ResultSeconds = 0.3;
    constexpr double SelectSeconds = 0.2;
    // One editor round: this many notes are added (one per update), undone, then redone.
    constexpr std::size_t EditorNotes = 256;
    constexpr int EditorRoundsPerEntry = 4;
} // namespace

StressDriver::StressDriver(const DiagnosticsLaunchOptions::StressRun &run, GameplayLaunchStore &store,
                           std::filesystem::path songsRoot, const MusicLoading musicLoading, ChartLoadWorkers &workers)
    : run_(run), store_(store), songsRoot_(std::move(songsRoot)), musicLoading_(musicLoading), loader_(workers)
{
}

bool StressDriver::LoadPatterns()
{
    if (patterns_)
        return !patterns_->empty();
    auto &patterns = patterns_.emplace();
    const auto catalog = SongCatalog{}.Load(songsRoot_);
    for (const auto &song : catalog.songs)
    {
        for (const auto &pattern : song.patterns)
        {
            if (!IsSupportedPlayGameMode(pattern.pattern.mode))
                continue;
            GameplayLaunchRequest request = LaunchRequestOf(song, pattern);
            request.songsRoot = songsRoot_;
            request.musicLoading = musicLoading_;
            request.loadingStartWait = false;
            patterns.push_back(std::move(request));
        }
    }
    game_log::Write(std::format("stress: {} playable patterns under the Songs folder", patterns.size()));
    return !patterns.empty();
}

GameplayLaunchRequest StressDriver::NextRequest()
{
    return (*patterns_)[next_++ % patterns_->size()];
}

void StressDriver::Enter(SceneManager &scenes, const std::string_view scene)
{
    if (sceneChangeRequested_)
        return;
    sceneChangeRequested_ = scenes.ChangeScene(scene);
}

void StressDriver::Update(const UpdateContext &context, SceneManager &scenes)
{
    if (quitting_)
        return;
    const std::string_view current = scenes.CurrentSceneId();
    if (current != scene_)
    {
        scene_ = current;
        sceneEnteredAt_ = context.totalSeconds;
        sceneChangeRequested_ = false;
        retired_ = false;
    }
    if (context.totalSeconds >= nextReport_)
    {
        nextReport_ += 10.0;
        game_log::Write(std::format("stress: {:.0f}s, {} cycles, {} editor edits, scene {}", context.totalSeconds,
                                    cycles_, edits_, scene_));
    }
    if (context.totalSeconds >= run_.seconds)
    {
        quitting_ = true;
        game_log::Write(std::format("stress: done after {:.0f}s, {} cycles, {} editor edits", context.totalSeconds,
                                    cycles_, edits_));
        scenes.Quit();
        return;
    }
    if (!LoadPatterns())
    {
        quitting_ = true;
        game_log::Write("stress: no playable pattern under the Songs folder; nothing to repeat");
        scenes.Quit();
        return;
    }
    if (run_.routine == DiagnosticsLaunchOptions::StressRun::Routine::Cycle)
        UpdateCycle(context, scenes);
    else
        UpdateEditor(scenes);
}

// Song select -> play -> result -> song select, as fast as the Scenes allow.
void StressDriver::UpdateCycle(const UpdateContext &context, SceneManager &scenes)
{
    const double inScene = context.totalSeconds - sceneEnteredAt_;
    if (scene_ == LogoSceneId)
    {
        Enter(scenes, LobbySceneId);
        return;
    }
    if (scene_ == LobbySceneId)
    {
        if (inScene < SelectSeconds || sceneChangeRequested_)
            return;
        if (!loader_.Busy())
            loader_.Start(NextRequest());
        auto loaded = loader_.Poll();
        if (!loaded)
            return;
        if (!loaded->Succeeded())
        {
            game_log::Write("stress: a pattern did not load: " +
                            (loaded->diagnostics.empty() ? std::string{} : loaded->diagnostics.front().message));
            return;
        }
        store_.SetValidated((*patterns_)[(next_ - 1) % patterns_->size()], std::move(loaded->session));
        Enter(scenes, RhythmTestSceneId);
        return;
    }
    if (scene_ == RhythmTestSceneId)
    {
        auto *play = dynamic_cast<RhythmTestScene *>(scenes.CurrentScene());
        if (play != nullptr && !retired_ && inScene >= PlaySeconds)
            retired_ = play->RetireForStress(context);
        return;
    }
    if (scene_ == ResultSceneId && inScene >= ResultSeconds && !sceneChangeRequested_)
    {
        ++cycles_;
        Enter(scenes, LobbySceneId);
    }
}

// Notes are added one per update, then undone and redone the same way; every few rounds the editor is left and
// entered again, so its Scene, view and document are built anew.
void StressDriver::UpdateEditor(SceneManager &scenes)
{
    if (scene_ != EditorSceneId)
    {
        if (sceneChangeRequested_)
            return;
        store_.Set(NextRequest());
        Enter(scenes, EditorSceneId);
        editorPhase_ = 0;
        editorStep_ = 0;
        return;
    }
    auto *editor = dynamic_cast<EditorScene *>(scenes.CurrentScene());
    EditorWorkspace *const workspace = editor != nullptr ? &editor->StressWorkspace() : nullptr;
    if (workspace == nullptr || sceneChangeRequested_)
        return;
    const int round = editorPhase_ / 3;
    if (round >= EditorRoundsPerEntry)
    {
        Enter(scenes, EditorSongSelectSceneId);
        return;
    }
    const int phase = editorPhase_ % 3;
    if (phase == 0)
    {
        // The first beat of measures far past the chart's own notes, Don: a valid position under any time
        // signature, and no existing note is replaced.
        // A refusal here means the stress routine itself is wrong, so it stops the run as it always has.
        if (const auto refused = workspace->AddNote({1000 + static_cast<std::int64_t>(editorStep_), {}}, 1))
            throw std::invalid_argument(refused->message);
    }
    else if (phase == 1)
        workspace->Undo();
    else
        workspace->Redo();
    ++edits_;
    if (++editorStep_ < EditorNotes)
        return;
    editorStep_ = 0;
    ++editorPhase_;
}

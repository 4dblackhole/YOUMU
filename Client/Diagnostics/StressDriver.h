#pragma once
#include "Diagnostics/LaunchDiagnostics.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "GameFlow/PlaySessionLoader.h"
#include "PhantomCore.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// The hidden stress route (--stress=..., see DiagnosticsLaunchOptions). It drives the real Scenes from the game's
// update, after the Scene on screen updated, the way a very fast player would: it never runs in a normal start.
// A cycle enters play through the same PlaySessionLoader + SetValidated path as song select. The editor routine
// adds, undoes and redoes notes in the real editor workspace. The run quits after its time.
class StressDriver final
{
  public:
    // store: the launch store the game client lends its Scenes; workers: its chart load workers. The game client
    // declares both before the driver, so they outlive it.
    StressDriver(const DiagnosticsLaunchOptions::StressRun &run, GameplayLaunchStore &store,
                 std::filesystem::path songsRoot, MusicLoading musicLoading, ChartLoadWorkers &workers);
    void Update(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes);

  private:
    void UpdateCycle(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes);
    void UpdateEditor(PhantomCore::SceneManager &scenes);
    void Enter(PhantomCore::SceneManager &scenes, std::string_view scene);
    [[nodiscard]] bool LoadPatterns();
    [[nodiscard]] GameplayLaunchRequest NextRequest();

    const DiagnosticsLaunchOptions::StressRun run_;
    // style-allow(reference-member): ClientLogic: no engine dependency (the game client's, see the constructor)
    GameplayLaunchStore &store_;
    const std::filesystem::path songsRoot_;
    const MusicLoading musicLoading_;
    // The playable patterns of the Songs folder, read once on first use.
    std::optional<std::vector<GameplayLaunchRequest>> patterns_;
    std::size_t next_{};
    PlaySessionLoader loader_;
    std::string scene_;          // The Scene seen in the last Update.
    double sceneEnteredAt_{};    // When it became the Scene on screen.
    bool sceneChangeRequested_{}; // Asked for a change that has not happened yet.
    bool retired_{};
    std::uint64_t cycles_{};
    std::uint64_t edits_{};
    int editorPhase_{};
    std::size_t editorStep_{};
    double nextReport_{10.0};
    bool quitting_{};
};

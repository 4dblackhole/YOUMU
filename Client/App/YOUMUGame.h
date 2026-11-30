#pragma once

#include "PhantomCore.h"

#include "GameFlow/GameplayLaunchStore.h"
#include "Texts/TextCatalog.h"
#include "App/OptionSettings.h"
#include "Diagnostics/LaunchDiagnostics.h"
#include "Diagnostics/StressDriver.h"
#include "Mode/Results/IPlayResult.h"
#include "Presentation/PerformanceBand.h"
#include "Presentation/VolumeOverlay.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
class SongLibrary;
class GameDiagnostics;

// The Client root for YOUMU.  The Engine owns the platform loop while
// this class selects the game window policy and registers game-owned Scenes.
class YOUMUGame final : public PhantomCore::SceneGameClient
{
  public:
    // diagnostics receives the engine's records and the one-second samples; it is owned by wWinMain and may
    // be null (no records). launch carries the hidden switches that fail on purpose.
    YOUMUGame(bool smokeTest, std::string initialSceneId, bool rhythmDebugMode = false,
              GameDiagnostics *diagnostics = nullptr, DiagnosticsLaunchOptions launch = {});

    [[nodiscard]] PhantomCore::EngineConfig GetEngineConfig() const override;

  protected:
    void RegisterScenes(PhantomCore::SceneManager &scenes) override;
    [[nodiscard]] std::string_view InitialSceneId() const noexcept override;
    void OnClientInitialized(const PhantomCore::EngineServices &services) override;
    void OnClientUpdated(const PhantomCore::UpdateContext &context) override;
    void OnClientShuttingDown() noexcept override;

  private:
    std::unique_ptr<PhantomCore::GameScene> CreateResultScene();
    void RestoreSavedAudioDriver(PhantomCore::AudioSystem &audio) const;
    void SaveDraggedWindowPosition();
    void RecordDiagnostics(const PhantomCore::UpdateContext &context, bool measured);
    void FailOnceForTest(const PhantomCore::UpdateContext &context);
    // Option.ini's DeviceRemovedData, or on for a watch mode run.
    [[nodiscard]] bool DeviceRemovedData() const noexcept;
    // The graphics driver's own crash dumps: asked for in a watch mode run, unless Option.ini's
    // DeviceRemovedData=1 chose the device removed data instead (the two are not used together).
    [[nodiscard]] bool GpuCrashDumps() const noexcept;

    const bool smokeTest_{};
    bool showPerformanceOverlay_{};
    const bool rhythmDebugMode_{};
    const std::string initialSceneId_;
    std::shared_ptr<GameplayLaunchStore> launchRequest_;
    // The play Scene's result exit: RhythmTestScene keeps a reference and fills it (lent as texts_ is, below).
    std::unique_ptr<IPlayResult> pendingResult_;
    // The pending result came from a record (song select), so the result screen does not save it.
    bool pendingResultRecorded_{};
    // Lent to the Scenes and their factories. Those sit in the base's SceneManager, which C++ destroys after these
    // members, but the engine always calls SceneGameClient::Shutdown first, and it destroys every Scene and factory.
    TextCatalog texts_;
    OptionSettings optionSettings_;
    // Declared after optionSettings_, which every SongLibrary borrows, so the library goes first.
    std::shared_ptr<SongLibrary> songLibrary_;
    PerformanceBand performanceBand_;
    PhantomCore::IRenderRateControl *renderRateControl_{}; // Engine-owned.
    VolumeOverlay volumeOverlay_;
    PhantomCore::IWindowControl *windowControl_{};         // Engine-owned; null in offscreen runs.
    std::uint64_t lastPerformanceMeasurementIndex_{};
    GameDiagnostics *const diagnostics_{}; // Owned by wWinMain; null when nothing is recorded.
    const DiagnosticsLaunchOptions launch_;
    // Only a --stress=... run has one (hidden test route).
    std::optional<StressDriver> stress_;
    std::string loggedScene_;
    bool failedForTest_{};
};

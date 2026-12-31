#pragma once

#include "PhantomCore.h"

#include "EditorScene/Submodules/EditorAnalysisController.h"
#include "GameFlow/AudioDeviceHold.h"
#include "GameFlow/ChartLoadJob.h"
#include "Records/RecordWriter.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "GameFlow/OsuChartReader.h"
#include "GameFlow/PlayResultSlot.h"
#include "GameFlow/RandomSeeds.h"
#include "GameFlow/SongLibrary.h"
#include "Texts/TextCatalog.h"
#include "App/ExitSave.h"
#include "App/FolderOpener.h"
#include "App/OptionSettings.h"
#include "App/SkinSetSelection.h"
#include "Diagnostics/LaunchDiagnostics.h"
#include "Diagnostics/StressDriver.h"
#include "Screenshots/ScreenshotCapture.h"
#include "YOUMUAssets.h"
#include "Presentation/PerformanceBand.h"
#include "Presentation/ToastStack.h"
#include "Presentation/UiTheme.h"
#include "Presentation/VolumeOverlay.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
class GameDiagnostics;

// The Client root for YOUMU.  The Engine owns the platform loop while
// this class selects the game window policy and registers game-owned Scenes.
class YOUMUGame final : public PhantomCore::SceneGameClient
{
  public:
    // assets: the built-in assets wWinMain owns and installed before the game; they outlive it. diagnostics
    // receives the engine's records and the one-second samples; it is owned by wWinMain and may be null (no
    // records). launch carries the hidden switches that fail on purpose.
    YOUMUGame(const BuiltInAssets &assets, bool smokeTest, std::string initialSceneId, bool rhythmDebugMode = false,
              GameDiagnostics *diagnostics = nullptr, DiagnosticsLaunchOptions launch = {});
    // Logs the image leases the engine's Shutdown found still live (their owners outlived the screens).
    ~YOUMUGame() override;
    YOUMUGame(const YOUMUGame &) = delete;
    YOUMUGame &operator=(const YOUMUGame &) = delete;

    [[nodiscard]] PhantomCore::EngineConfig GetEngineConfig() const override;

  protected:
    void RegisterScenes(PhantomCore::SceneManager &scenes) override;
    [[nodiscard]] std::string_view InitialSceneId() const noexcept override;
    void OnClientInitialized(const PhantomCore::EngineServices &services) override;
    // The corner toasts hold the pointer over them, so a click on one never reaches the screen behind.
    [[nodiscard]] bool ClaimsPointer(const PhantomCore::UpdateContext &context) override;
    void OnClientUpdated(const PhantomCore::UpdateContext &context) override;
    // Saves the frame an F12 asked for, once every screen is drawn.
    void OnClientRendered(const PhantomCore::RenderContext &context) override;
    void OnClientShuttingDown() noexcept override;
    // Windows is ending the session and may end the process without the shutdown above: the options and the queued
    // records are saved before this returns (SaveAtSessionEnd). It only saves; the game goes on. The engine calls it
    // through IGameClient.
    void OnSessionEnding() noexcept override;

  private:
    void RestoreSavedAudioDriver(PhantomCore::AudioSystem &audio) const;
    // Turns the saved Strict clock sync on, on an audio system that has it.
    void ApplySavedClockCorrection(PhantomCore::AudioSystem &audio) const;
    // Lets go of a device held alone while the window is behind another program's and no chart plays, and takes it
    // again (AudioDeviceHold); a change that failed is logged.
    void UpdateAudioDeviceHold(const PhantomCore::UpdateContext &context);
    void SaveDraggedWindowPosition();
    void RecordDiagnostics(const PhantomCore::UpdateContext &context, bool measured);
    void FailOnceForTest(const PhantomCore::UpdateContext &context);
    // F12 (and the screenshot stress) asks for a screenshot; ended ones become toasts.
    void UpdateScreenshots(const PhantomCore::UpdateContext &context);
    // Option.ini's DeviceRemovedData, or on for a watch mode run.
    [[nodiscard]] bool DeviceRemovedData() const noexcept;
    void InitializeSkins();
    // The graphics driver's own crash dumps: asked for in a watch mode run, unless Option.ini's
    // DeviceRemovedData=1 chose the device removed data instead (the two are not used together).
    [[nodiscard]] bool GpuCrashDumps() const noexcept;

    const bool smokeTest_{};
    bool showPerformanceOverlay_{};
    const bool rhythmDebugMode_{};
    const std::string initialSceneId_;
    // Borrowed from wWinMain, which declares it before the game and destroys it after Run returns.
    const BuiltInAssets &assets_; // style-allow(reference-member): domain type: no anchor
    // One per process, owned here instead of a singleton: the UI faces, resolved once from the built-in assets.
    // Declared before everything that borrows it (the performance band, the volume overlay); the Scenes and views
    // that borrow it are destroyed in Shutdown, before any member.
    const UiFonts fonts_;
    // The control styles made from the colours and fonts_ (which it borrows, so it is declared after them), lent like
    // the fonts to the Scenes whose screens make controls. Refreshed from skins_ once the screen visuals exist and
    // whenever the skin changes (themeSkinRevision_ is the skin revision it was last filled from).
    UiTheme theme_;
    // One per process, owned here instead of a singleton: chart, song list and editor document loads. Declared
    // before everything that borrows it (song libraries, the stress driver); the Scenes that borrow it are
    // destroyed in Shutdown, before any member.
    ChartLoadWorkers chartLoads_;
    // One per process for the editor's audio analysis, lent to each editor Scene.
    AudioAnalysisWorker editorAnalysis_;
    // One per process: saves play records off the main thread, lent to each result Scene. Its destructor
    // finishes the saves still queued, so a record is kept even when the game closes right after a play.
    RecordWriter records_;
    // One per process, owned here instead of a singleton: the selected skin set. Lent to the Scenes and views
    // created here, which are destroyed in Shutdown before any member; the options panel changes it.
    SkinSetSelection skins_;
    // The next play or editor launch. Lent to the Scenes, the retry a result Scene owns and the stress driver; the
    // Scenes are destroyed in Shutdown, before any member, and the stress driver is declared after it.
    GameplayLaunchStore launchStore_;
    // Draws the Random seed of a play whose options name none. Lent to the song select Scenes, which are destroyed in
    // Shutdown before any member.
    SystemRandomSeeds randomSeeds_;
    // The result waiting for the next result Scene. The play Scene and game song select put their result here and
    // the result Scene factory takes it; all of them are destroyed in Shutdown, before any member.
    PlayResultSlot results_;
    // Whether an audio device asked for alone is kept; the play Scene tells it when a chart runs.
    AudioDeviceHold audioDeviceHold_;
    // Lent to the Scenes and the views they create, which are destroyed in Shutdown before any member, and to the
    // performance band declared after it.
    TextCatalog texts_;
    // Lent to the Scenes and their views like texts_, and to the song libraries and the volume overlay declared
    // after it.
    OptionSettings optionSettings_;
    // Lent to difficulties_, declared after it.
    const OsuChartReader osuCharts_;
    // One per process: measures the listed charts' difficulties while a song select is shown and keeps them. Lent to the
    // song libraries declared after it.
    ChartDifficulties difficulties_;
    // The title and game song select share this one, so a song keeps playing and stays selected between them;
    // editor song select keeps its own list and preview. Lent to those Scenes, which are destroyed in Shutdown before
    // any member. Each borrows optionSettings_, chartLoads_ and difficulties_ (declared before them) and AudioPlayback() (a base
    // member, so it outlives every member).
    SongLibrary titleLibrary_;
    SongLibrary editorLibrary_;
    PerformanceBand performanceBand_;
    PhantomCore::Borrowed<PhantomCore::IRenderRateControl> renderRateControl_; // Engine-owned.
    VolumeOverlay volumeOverlay_;
    // Opens the screenshot folder from a toast's click; lent to toasts_, declared after it.
    ExplorerFolderOpener folderOpener_;
    // F12 screenshots in <game>/Data/Screenshots, and the corner toasts that report them. The toasts borrow fonts_,
    // skins_ and folderOpener_, declared before them.
    ScreenshotCapture screenshots_;
    ToastStack toasts_;
    PhantomCore::Borrowed<PhantomCore::IWindowControl> windowControl_;         // Engine-owned; null in offscreen runs.
    std::uint64_t lastPerformanceMeasurementIndex_{};
    std::uint64_t themeSkinRevision_{};
    const PhantomCore::Borrowed<GameDiagnostics> diagnostics_; // Owned by wWinMain; null when nothing is recorded.
    const DiagnosticsLaunchOptions launch_;
    // Only a --stress=... run has one (hidden test route).
    std::optional<StressDriver> stress_;
    std::string loggedScene_;
    bool failedForTest_{};
};

#include "YOUMUGame.h"

#include "App/AssetPaths.h"
#include "Catalog/SongCatalog.h"
#include "Contract/ContractFailure.h"
#include "EditorScene/EditorScene.h"
#include "GameFlow/GameplayReplay.h"
#include "GameFlow/GameplayRetry.h"
#include "GameFlow/SongLibrary.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "GameScene/YOUMULogoScene/YOUMULogoScene.h"
#include "GameScene/MusicSelectScene/MusicSelectScene.h"
#include "GameScene/ResultScene/ResultScene.h"
#include "GameScene/RhythmTestScene/RhythmTestScene.h"
#include "Presentation/UiColors.h"
#include "Texts/WindowTitle.h"
#include "App/GameDataPaths.h"
#include "Diagnostics/GameDiagnostics.h"
#include "GameLog/GameLog.h"
#include "Diagnostics/GraphicsSwitches.h"
#include "Diagnostics/StressDriver.h"
#include "Records/LocalOffsetStore.h"
#include "Records/PlayRecordStore.h"
#include "Utf8/Utf8.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

using namespace PhantomCore;

namespace
{
    // How long the crash tests run. A device test loses the device after
    // DeviceTestFrames; a stall test holds one Update for StallTestHold, past
    // the shortened limit, and then needs time to be seen running again.
    constexpr std::uint64_t DeviceTestFrames = 600;
    constexpr std::uint64_t StallTestFrames = 600;
    // An exception or a crash test ends the run itself, half a second in.
    constexpr std::uint64_t FailTestFrames = 100000;
    constexpr double StallTestLimitSeconds = 1.0;
    constexpr DWORD StallTestHoldMilliseconds = 3000;

    // The file images no screen holds any more that the renderer keeps, so a screen entered again does not read them:
    // the Default Skin has some 220 images, and a full HD chart background takes about 11 MB with its mip levels.
    constexpr ReleasedImageLimits KeptImages{256, 192ULL * 1024 * 1024};

    // The log's word for the audio output: Option.ini's name, or NoSound.
    [[nodiscard]] std::string_view Name(const AudioOutputBackend output) noexcept
    {
        if (output == AudioOutputBackend::NoSound)
            return "NoSound";
        return AudioOutputName(output).value_or("unknown");
    }

    [[nodiscard]] std::string_view Name(const Language language) noexcept
    {
        const auto code = LanguageCode(language);
        return code.empty() ? std::string_view{"unknown"} : code;
    }

    // The settings the engine's own start record does not show.
    void LogOptions(const OptionSettings &options, const bool deviceRemovedData)
    {
        const OptionValues &values = options.Values();
        game_log::Write(
            std::format("options: audio {} buffer {}, strict clock sync {}, language {}, songs {}, device removed data {}",
                        Name(values.audioOutput),
                        BufferLengthName(values.audioBufferLength),
                        values.strictClockSync ? "on" : "off",
                        Name(values.language),
                        utf8::PathToUtf8Lossy(options.SongsRoot()),
                        deviceRemovedData ? "on" : "off"));
        // What Option.ini asks of the graphics device; the engine's own start record shows what it got.
        game_log::Write(DescribeGraphicsSwitches(values));
    }

    // What the result Scene factory borrows. Each is a game client member or ScreenVisuals() (a base member); the
    // factory is kept by the SceneManager, which the engine's Shutdown clears before the game client's members are
    // destroyed. It holds no pointer to the game client, so the client's SceneManager does not lead back to it.
    struct ResultSceneSources
    {
        Borrowed<PlayResultSlot> results;
        GameplayLaunchStore &launchStore; // style-allow(reference-member): ClientLogic: no engine dependency
        ChartLoadWorkers &chartLoads; // style-allow(reference-member): ClientLogic: no engine dependency
        Borrowed<ScreenVisual2DManager> visuals;
        Borrowed<const TextCatalog> texts;
        Borrowed<const SkinSetSelection> skins;
        Borrowed<const UiTheme> theme;
        Borrowed<RecordWriter> records;
        const BuiltInAssets &assets; // style-allow(reference-member): domain type: no anchor
        // The music volume for the music a completed play left playing.
        Borrowed<const OptionSettings> options;
        // Tell how an MP4 export ended.
        Borrowed<ToastStack> toasts;
        // A smoke or rhythm debug run saves no record.
        bool realPlay{};
    };

    // A smoke run keeps what it measures to itself.
    std::optional<std::filesystem::path> DifficultyDatabase(const bool smokeTest)
    {
        const auto caches = smokeTest ? std::nullopt : GameCacheDirectory();
        return caches ? std::optional{*caches / L"Difficulty.sqlite3"} : std::nullopt;
    }

    std::unique_ptr<GameScene> CreateResultScene(const ResultSceneSources &sources)
    {
        auto launch = sources.launchStore.Snapshot();
        // As the play showed it: its loading screen may have changed the brightness it was entered with (an MP4 of it).
        launch.backgroundBrightness = sources.options->Values().backgroundBrightness;
        ResultViewContext display{launch.songTitle, launch.patternCreator, launch.IsValid(), launch.songArtist};
        display.difficulty = launch.difficulty;
        display.backgroundPath = launch.backgroundPath;
        display.backgroundOffsetX = launch.backgroundOffsetX;
        display.backgroundOffsetY = launch.backgroundOffsetY;
        // A play saves its record once; a record opened from song select is only shown again.
        auto taken = sources.results->Take();
        if (sources.realPlay && !taken.recorded && launch.IsValid())
            display.recordDatabase = PlayRecordDatabasePath(sources.assets.ExecutableDirectory());
        // A retry restores the played selection without retaining any note, timer or voice from the completed
        // session.
        std::unique_ptr<IResultLaunch> retry, replay;
        ResultVideo video{std::nullopt, std::nullopt, sources.toasts};
        const bool launchable = display.canRetry && taken.result != nullptr;
        if (launchable && GameplayReplay::HasReplay(*taken.result, taken.record))
        {
            video.source.emplace(ReplayExport::Source{
                {sources.chartLoads, sources.texts, sources.skins, sources.theme, sources.visuals}, launch,
                LocalOffsetFilePath(sources.assets.ExecutableDirectory()),
                GameVideoDirectory(sources.assets.ExecutableDirectory())});
            video.record = taken.record;
            replay = std::make_unique<GameplayReplay>(sources.launchStore, sources.chartLoads, *sources.texts,
                                                      std::move(taken.record), launch.effectPath,
                                                      LocalOffsetFilePath(sources.assets.ExecutableDirectory()));
        }
        if (display.canRetry)
            retry = std::make_unique<GameplayRetry>(sources.launchStore, std::move(launch), sources.chartLoads,
                                                    LocalOffsetFilePath(sources.assets.ExecutableDirectory()));
        ResultMusic music{sources.results, sources.options};
        return std::make_unique<ResultScene>(std::move(taken.result), *sources.visuals, *sources.texts, *sources.skins,
                                             *sources.theme, *sources.records, std::move(display), std::move(retry),
                                             std::move(music), std::move(replay), std::move(video));
    }
} // namespace

YOUMUGame::YOUMUGame(const BuiltInAssets &assets, const bool smokeTest, std::string initialSceneId,
                     const bool rhythmDebugMode, GameDiagnostics *diagnostics, DiagnosticsLaunchOptions launch)
    : smokeTest_(smokeTest), showPerformanceOverlay_(smokeTest), rhythmDebugMode_(rhythmDebugMode),
      initialSceneId_(std::move(initialSceneId)), assets_(assets), fonts_(assets), theme_(fonts_), skins_(assets),
      texts_(assets), optionSettings_(OptionSettings::NextToExecutable(assets), assets),
      difficulties_(DifficultyDatabase(smokeTest), DifficultyRules{&osuCharts_}),
      titleLibrary_(AudioPlayback(), optionSettings_, assets_, chartLoads_, difficulties_, SongFolders::Screen::Gameplay),
      editorLibrary_(AudioPlayback(), optionSettings_, assets_, chartLoads_, difficulties_, SongFolders::Screen::Editor),
      performanceBand_(fonts_, texts_),
      volumeOverlay_(fonts_, texts_, optionSettings_),
                     screenshots_(GameScreenshotDirectory(assets.ExecutableDirectory())),
      toasts_(fonts_, skins_, folderOpener_), diagnostics_(diagnostics), launch_(std::move(launch))
{
    // Invalid/unwritable settings must not prevent startup. The options panel
    // retains the load warning until the user successfully saves new settings.
    if (const auto warning = optionSettings_.Load())
        game_log::Write("Option.ini was not read: " + *warning);
    LogOptions(optionSettings_, DeviceRemovedData());
    if (diagnostics_ && launch_.watch)
        diagnostics_->Watch();
    GameplayLaunchRequest initialRequest;
    initialRequest.songsRoot = optionSettings_.SongsRoot();
    launchStore_.Set(std::move(initialRequest));
    if (launch_.stress)
        stress_.emplace(*launch_.stress, launchStore_, optionSettings_.SongsRoot(),
                        optionSettings_.Values().musicLoading, chartLoads_);
    texts_.SetLanguage(optionSettings_.Values().language);
    // A run with a window tells the player where the record of a fatal error is; a hidden run shows nothing.
    if (diagnostics_ && !smokeTest_)
        diagnostics_->ShowFatalErrors(std::wstring(texts_.Get("Startup.logNote")));
    for (const auto &diagnostic : texts_.Diagnostics())
        game_log::Write("texts: " + diagnostic);
    InitializeSkins();
}

// A former version saved the skin in Option.ini. It leaves Option.ini only once Asset/Skins/skin.ini has it. A smoke run
// uses the player's settings and changes none of them.
void YOUMUGame::InitializeSkins()
{
    const auto &former = optionSettings_.Values().formerSkinSet;
    if (former)
        skins_.Initialize(*former);
    else
        skins_.Initialize();
    game_log::Write("skin: " + utf8::ToUtf8Lossy(skins_.CurrentName()));
    if (!former || smokeTest_)
        return;
    if (const auto problem = skins_.KeepSavedName())
        game_log::Write("The skin stays in Option.ini: " + *problem);
    else
        optionSettings_.ForgetFormerSkinSet();
}

// The watch mode only ever turns it on: Option.ini's own 1 stays on in a normal run.
bool YOUMUGame::DeviceRemovedData() const noexcept
{
    return optionSettings_.Values().deviceRemovedData || launch_.watch;
}

bool YOUMUGame::GpuCrashDumps() const noexcept
{
    return launch_.watch && !optionSettings_.Values().deviceRemovedData;
}

EngineConfig YOUMUGame::GetEngineConfig() const
{
    // A smoke run ends itself after a few frames; any other run runs until the player leaves.
    const auto smokeFrames = [this](const std::uint64_t frames) -> std::optional<std::uint64_t>
    {
        return smokeTest_ ? std::optional<std::uint64_t>(frames) : std::nullopt;
    };
    EngineConfig config;
    // A watch mode run says so in its title, so the player sees which way the game was started.
    config.windowTitle = GameWindowTitle(launch_.watch ? texts_.Get("Startup.watchTitle") : std::wstring_view{});
    config.windowWidth = optionSettings_.Values().windowWidth;
    config.windowHeight = optionSettings_.Values().windowHeight;
    config.windowMode = optionSettings_.Values().windowMode;
    config.windowPosition = optionSettings_.Values().windowPosition;
    const auto color = ui_colors::ClearBackground;
    config.clearColor = {color.red, color.green, color.blue, color.alpha};
    config.releasedImages = KeptImages;
    config.renderRateMode = optionSettings_.Values().renderRate;
    config.audio.preferredBackend = optionSettings_.Values().audioOutput;
    config.audio.dspBufferLength = optionSettings_.Values().audioBufferLength;
    // Restore the named device after enumeration instead of trusting a stale index.
    config.audio.driverIndex.reset();
    config.audio.fallBackToWasapi = true;
    config.audio.allowNoSoundFallback = true;
    config.showWindow = !smokeTest_;
    config.autoExitAfterRenderedFrames = smokeFrames(3);

    config.diagnostics.sink = diagnostics_.Get();
    config.diagnostics.graphicsDeviceRemovedData = DeviceRemovedData();
    config.diagnostics.gpuCrashDumps = GpuCrashDumps();
    config.diagnostics.graphics = GraphicsSwitchesForRun(optionSettings_.Values());
    config.renderRateOverrideHz = RenderRateOverrideForRun(optionSettings_.Values());
    config.diagnostics.mainLoopStallSeconds = GameDiagnostics::StallSeconds(launch_.watch);
    // The hidden crash tests need more than a smoke run's three frames.
    using CrashTest = DiagnosticsLaunchOptions::CrashTest;
    if (launch_.crashTest == CrashTest::RemoveGraphicsDevice)
    {
        config.diagnostics.removeGraphicsDeviceAfterRenderedFrames = DeviceTestFrames;
        config.autoExitAfterRenderedFrames.reset();
    }
    if (launch_.crashTest == CrashTest::HangGraphicsDevice)
    {
        config.diagnostics.hangGraphicsDeviceAfterRenderedFrames = DeviceTestFrames;
        config.autoExitAfterRenderedFrames.reset();
    }
    if (launch_.crashTest == CrashTest::StallMainLoop)
    {
        config.diagnostics.mainLoopStallSeconds = StallTestLimitSeconds;
        config.autoExitAfterRenderedFrames = smokeFrames(StallTestFrames);
    }
    // The tests that fail in one Update need a few frames more.
    constexpr std::array FailingInUpdate{CrashTest::ThrowException, CrashTest::Crash, CrashTest::BrokenBorrow,
                                         CrashTest::BrokenContract};
    if (launch_.crashTest && std::ranges::find(FailingInUpdate, *launch_.crashTest) != FailingInUpdate.end())
        config.autoExitAfterRenderedFrames = smokeFrames(FailTestFrames);
    return config;
}

void YOUMUGame::RegisterScenes(SceneManager &scenes)
{
    if (smokeTest_ && initialSceneId_ == EditorSceneId)
    {
        const auto catalog = SongCatalog{}.Load(optionSettings_.SongsRoot());
        const auto song = std::ranges::find_if(
            catalog.songs, [](const auto &entry) { return !entry.patterns.empty(); });
        if (song == catalog.songs.end())
            FailContract("Editor smoke requires an external Songs chart."); // The smoke run's setup, like StressDriver.
        GameplayLaunchRequest smokeRequest = LaunchRequestOf(*song, song->patterns.front());
        smokeRequest.songsRoot = optionSettings_.SongsRoot();
        launchStore_.Set(std::move(smokeRequest));
    }
    // Registration stops at the first failure.
    const auto requireRegistered = [](const bool registered)
    {
        if (!registered)
            FailContract("Failed to register the game Scenes.");
    };
    requireRegistered(scenes.RegisterScene<YOUMULogoScene>(std::string(LogoSceneId),
                                                           SceneRetention::KeepAlive, std::ref(ScreenVisuals()),
                                                           std::ref(texts_), std::ref(optionSettings_),
                                                           std::ref(skins_), std::cref(theme_),
                                                           std::ref(titleLibrary_)));
    requireRegistered(scenes.RegisterScene<MusicSelectScene>(std::string(LobbySceneId),
                                                             SceneRetention::KeepAlive, std::ref(ScreenVisuals()),
                                                             std::ref(titleLibrary_), std::ref(launchStore_),
                                                             std::ref(chartLoads_),
                                                             SongSelectPurpose::Gameplay,
                                                             std::ref(texts_), std::ref(optionSettings_),
                                                             std::ref(skins_), std::cref(theme_), std::cref(assets_),
                                                             std::ref(randomSeeds_), &results_, &toasts_));
    requireRegistered(scenes.RegisterScene<MusicSelectScene>(std::string(EditorSongSelectSceneId),
                                                             SceneRetention::KeepAlive, std::ref(ScreenVisuals()),
                                                             std::ref(editorLibrary_), std::ref(launchStore_),
                                                             std::ref(chartLoads_), SongSelectPurpose::Editor,
                                                             std::ref(texts_),
                                                             std::ref(optionSettings_), std::ref(skins_),
                                                             std::cref(theme_), std::cref(assets_),
                                                             std::ref(randomSeeds_)));
    requireRegistered(scenes.RegisterScene<EditorScene>(std::string(EditorSceneId),
                                                        SceneRetention::DestroyOnExit, std::ref(ScreenVisuals()),
                                                        std::ref(launchStore_), std::ref(editorAnalysis_),
                                                        std::ref(texts_),
                                                        std::cref(skins_), std::cref(theme_),
                                                        std::ref(optionSettings_), std::ref(chartLoads_),
                                                        PlayRecordDatabasePath(assets_.ExecutableDirectory())));
    requireRegistered(scenes.RegisterScene<RhythmTestScene>(std::string(RhythmTestSceneId),
                                                            // Gameplay routes keep only their factory while inactive.
                                                            // The concrete mode Scene is constructed on entry and
                                                            // destroyed as soon as it transfers its result.
                                                            SceneRetention::DestroyOnExit, std::ref(launchStore_),
                                                            std::ref(AudioPlayback()), std::ref(chartLoads_),
                                                            std::ref(ScreenVisuals()), std::cref(skins_),
                                                            std::cref(theme_), std::cref(assets_), rhythmDebugMode_,
                                                            std::ref(texts_),
                                                            std::ref(results_), std::ref(optionSettings_),
                                                            &audioDeviceHold_));
    const ResultSceneSources resultSources{results_, launchStore_, chartLoads_, ScreenVisuals(), texts_, skins_,
                                           theme_, records_, assets_, optionSettings_, toasts_,
                                           !smokeTest_ && !rhythmDebugMode_};
    requireRegistered(scenes.RegisterScene(std::string(ResultSceneId), SceneRetention::DestroyOnExit,
                                           [resultSources] { return CreateResultScene(resultSources); }));
}

std::string_view YOUMUGame::InitialSceneId() const noexcept
{
    return initialSceneId_;
}

void YOUMUGame::OnClientInitialized(const EngineServices &services)
{
    // This hook runs before the first update/render; output switching retains clips.
    RestoreSavedAudioDriver(*services.audio);
    ApplySavedClockCorrection(*services.audio);
    renderRateControl_ = PhantomCore::Borrowed<PhantomCore::IRenderRateControl>(services.renderRateControl);
    windowControl_ = PhantomCore::Borrowed<PhantomCore::IWindowControl>(services.windowControl);
    // The performance band is Client presentation, so the game owns it and
    // chooses F7 independently from Engine scheduling.
    performanceBand_.Initialize(ScreenVisuals());
    performanceBand_.SetVisible(showPerformanceOverlay_);
    // Alt+wheel volume on every screen; it runs after the screens, which ignore the wheel while Alt is held.
    volumeOverlay_.Initialize(ScreenVisuals(), services.windowControl);
    // F12 screenshot toasts above everything, in the same corner (they rise over the volume meters).
    toasts_.Initialize(ScreenVisuals(), *services.window);
    // The control styles take their skin parts now that images can be registered.
    theme_.Refresh(skins_, ScreenVisuals());
    themeSkinRevision_ = skins_.Revision();
}

void YOUMUGame::OnClientUpdated(const UpdateContext &context)
{
    // The options panel only saves the choice; the engine applies it from the next loop.
    if (renderRateControl_)
        renderRateControl_->SetMode(optionSettings_.Values().renderRate);
    SaveDraggedWindowPosition();
    // A new skin (the options drawer chose it this frame) gives the control styles its parts; the screens that live
    // through it see the theme's revision from the next frame.
    if (skins_.Revision() != themeSkinRevision_)
    {
        theme_.Refresh(skins_, ScreenVisuals());
        themeSkinRevision_ = skins_.Revision();
    }
    if (context.input.WasKeyPressed(VK_F7))
    {
        showPerformanceOverlay_ = !showPerformanceOverlay_;
        performanceBand_.SetVisible(showPerformanceOverlay_);
    }
    const bool measured = context.performance.has_value() &&
                          context.performance->measurementIndex != lastPerformanceMeasurementIndex_;
    if (measured)
    {
        performanceBand_.Refresh(*context.performance);
        lastPerformanceMeasurementIndex_ = context.performance->measurementIndex;
    }
    UpdateAudioDeviceHold(context);
    RecordDiagnostics(context, measured);
    FailOnceForTest(context);
    if (stress_)
        stress_->Update(context, Scenes());
    performanceBand_.Update();
    volumeOverlay_.Update(context.input, context.deltaSeconds);
    UpdateScreenshots(context);
}

bool YOUMUGame::ClaimsPointer(const UpdateContext &context)
{
    return toasts_.ClaimsPointer(context.input);
}

void YOUMUGame::UpdateScreenshots(const UpdateContext &context)
{
    // F12 works on every screen; the screenshot stress asks on every Update, past the engine's limit.
    const bool stressShots = launch_.stress.has_value() && launch_.stress->screenshots;
    if (context.input.WasKeyPressed(VK_F12) || stressShots)
        screenshots_.Request();
    for (const ScreenshotEnd &end : screenshots_.TakeEnded())
    {
        // The stress removes each file it saved at once, so a long run does not fill the disk. Files from before the
        // run are never touched; one taken with F12 during the run is removed too (a stress run keeps none).
        if (stressShots && end.notice == ScreenshotNotice::Saved && end.path)
        {
            // A file another program holds stays.
            std::error_code ignored;
            static_cast<void>(std::filesystem::remove(*end.path, ignored));
        }
        const ScreenshotNoticeText text = TextOf(end.notice);
        // A failed write names its error code, the others the file; a screenshot not taken names nothing.
        std::wstring detail;
        if (end.errorCode)
            detail = std::format(L"0x{:08X}", static_cast<std::uint32_t>(*end.errorCode));
        else if (end.path)
            detail = end.path->filename().wstring();
        toasts_.Show({text.tone, std::wstring(texts_.Get(text.titleKey)), texts_.Format(text.messageKey, detail),
                      screenshots_.Folder()});
    }
    toasts_.Update(context.input, context.deltaSeconds, volumeOverlay_.IsVisible());
    // The frame a screenshot is taken of shows the screens without the toasts.
    toasts_.SetHiddenForCapture(screenshots_.CapturesNextFrame());
}

void YOUMUGame::OnClientRendered(const RenderContext &context)
{
    screenshots_.Render(context);
    toasts_.SetHiddenForCapture(screenshots_.CapturesNextFrame());
}

// The log gets a line when the Scene on screen changes; the recent statistics get the engine's sample once a
// second. Neither writes to disk in a normal run beyond the Scene lines.
void YOUMUGame::RecordDiagnostics(const UpdateContext &context, const bool measured)
{
    const std::string_view scene = Scenes().CurrentSceneId();
    if (scene != loggedScene_)
    {
        loggedScene_ = scene;
        game_log::Write("scene: " + loggedScene_);
    }
    if (measured && diagnostics_)
        diagnostics_->AddSample(*context.performance, context.totalSeconds, scene);
}

// The hidden crash tests, half a second into the run and once: an Update that does not come back for a while
// (stall), one that throws (exception), one that faults the way a wild pointer does (crash), one that destroys what a
// Borrowed still points at (borrow), one that finds its precondition broken (contract).
void YOUMUGame::FailOnceForTest(const UpdateContext &context)
{
    if (failedForTest_ || context.totalSeconds < 0.5)
        return;
    failedForTest_ = true;
    using CrashTest = DiagnosticsLaunchOptions::CrashTest;
    if (launch_.crashTest == CrashTest::StallMainLoop)
    {
        game_log::Write("crash test: holding one Update");
        Sleep(StallTestHoldMilliseconds);
    }
    if (launch_.crashTest == CrashTest::ThrowException)
    {
        game_log::Write("crash test: throwing from Update");
        throw std::runtime_error("Crash test: an exception thrown on purpose."); // style-allow(throw): the crash test.
    }
    if (launch_.crashTest == CrashTest::Crash)
    {
        game_log::WriteNow("crash test: faulting in Update");
        // A test must not leave a Windows error box on screen. This is the only place that asks for that.
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        RaiseException(EXCEPTION_ACCESS_VIOLATION, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    }
    if (launch_.crashTest == CrashTest::BrokenBorrow)
    {
        game_log::WriteNow("crash test: removing a borrowed node");
        // Only builds that check borrows accept this test, and they stop in RemoveNode.
        Visual2DCanvas canvas;
        Visual2DNode &node = canvas.Root().CreateChild("crash test node");
        [[maybe_unused]] const Borrowed<Visual2DNode> borrow(node);
        static_cast<void>(canvas.RemoveNode(node.Id()));
    }
    if (launch_.crashTest == CrashTest::BrokenContract)
    {
        game_log::WriteNow("crash test: breaking a contract");
        FailContract("crash test: a precondition broken on purpose");
    }
}

// A framed window the user dragged starts in the same place next time.
void YOUMUGame::SaveDraggedWindowPosition()
{
    if (const auto error = TakeDraggedWindowPosition(optionSettings_, windowControl_.Get()))
        game_log::Write("The window position was not saved: " + *error);
}

YOUMUGame::~YOUMUGame()
{
    // Run destroys the game after its Shutdown, while wWinMain's log is open. A lease still live then belongs to an
    // owner that outlived its screen; the lease did nothing after the Shutdown, but the owner is a lifetime bug.
    if (const std::size_t left = ScreenVisuals().LeasesLeftAtShutdown(); left != 0)
        game_log::Write("image leases left at shutdown: " + std::to_string(left));
}

void YOUMUGame::OnClientShuttingDown() noexcept
{
    // Every option change of this run reaches Option.ini here, once (SaveOptionsAtExit), with a window move the last
    // frames did not take yet. The engine calls this for every way out of the main loop: the window's close box,
    // Alt+F4 and the menu's Exit. Nobody sees the screen any more, so a failure goes to the log.
    for (const std::string &problem : SaveOptionsAtExit(optionSettings_, windowControl_.Get()))
        game_log::Write(problem);
    // Music a play left playing stops before the engine shuts its audio down.
    results_.StopMusic();
    performanceBand_.Shutdown();
    volumeOverlay_.Shutdown();
    toasts_.Shutdown();
    // The theme's skin images end before the screen manager's Shutdown (no frame draws after this).
    theme_.ReleaseImages();
    // Run destroys its window and render rate service before the game client: the borrows end here.
    renderRateControl_.Reset();
    windowControl_.Reset();
}

void YOUMUGame::OnSessionEnding() noexcept
{
    // The lines reach the disk at once: the process may end without closing the log.
    game_log::WriteNow("Windows is ending the session: saving the options and the queued records");
    for (const std::string &problem : SaveAtSessionEnd(optionSettings_, windowControl_.Get(), records_))
        game_log::WriteNow(problem);
    game_log::WriteNow("the save for the session end is over");
}

void YOUMUGame::UpdateAudioDeviceHold(const UpdateContext &context)
{
    if (const auto failed = audioDeviceHold_.Update(context))
        game_log::Write("The audio device was not let go of or taken again: " + *failed);
}

void YOUMUGame::ApplySavedClockCorrection(AudioSystem &audio) const
{
    // Off is how the audio system starts, and one that cannot correct stays there.
    if (!optionSettings_.Values().strictClockSync || !audio.SupportsClockCorrection())
        return;
    if (const auto failed = audio.SetClockCorrection(true))
        game_log::Write("Strict clock sync was not turned on: " + *failed);
}

void YOUMUGame::RestoreSavedAudioDriver(AudioSystem &audio) const
{
    const auto &saved = optionSettings_.Values();
    if (audio.RequestedOutput() != saved.audioOutput || std::holds_alternative<DefaultAudioDriver>(saved.audioDriver))
        return;
    const auto &drivers = audio.OutputDrivers();
    const auto index = DriverIndexOf(saved.audioDriver);
    const std::string name = DriverNameOf(saved.audioDriver);
    auto selected = std::ranges::find_if(drivers, [&](const auto &driver) {
        return driver.driverIndex == index && (name.empty() || driver.name == name);
    });
    if (selected == drivers.end() && !name.empty())
        selected = std::ranges::find(drivers, name, &AudioDeviceInfo::name);
    if (selected == drivers.end()) return; // Keep the default device when hardware is unavailable.
    if (const auto failed = audio.SetOutputDriver(selected->driverIndex))
        game_log::Write("The saved audio device was not restored: " + *failed);
}

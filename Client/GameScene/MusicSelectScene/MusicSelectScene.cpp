#include "MusicSelectScene.h"
#include "App/AssetPaths.h"
#include "App/GameDataPaths.h"
#include "Contract/ContractFailure.h"
#include "Records/LocalOffsetStore.h"
#include "Records/PlayRecordStore.h"
#include "GameFlow/SongDeletion.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "Mode/PlayGameModeFactory.h"
#include "Submodules/MusicSelectView.h"
#include "GameFlow/SongLibrary.h"
#include "Submodules/SongSelectionText.h"
#include "Submodules/OsuImportAlert.h"
#include <utility>

using namespace PhantomCore;

using namespace song_select;

namespace
{
    // Whether a command leads to another screen, at once or once its chart is open.
    struct LeavesScreen
    {
        bool operator()(const SongSelectCommand::Back &) const noexcept { return true; }
        bool operator()(const SongSelectCommand::Launch &) const noexcept { return true; }
        bool operator()(const SongSelectCommand::CreateDifficulty &) const noexcept { return true; }
        bool operator()(const SongSelectCommand::OpenRecord &) const noexcept { return true; }
        bool operator()(const SongSelectCommand::EditPattern &) const noexcept { return true; }
        bool operator()(const auto &) const noexcept { return false; }
    };
} // namespace

MusicSelectScene::MusicSelectScene(ScreenVisual2DManager &visuals,
                                   SongLibrary &library, GameplayLaunchStore &request, ChartLoadWorkers &workers,
                                   SongSelectPurpose purpose,
                                   TextCatalog &texts, OptionSettings &options, SkinSetSelection &skin,
                                   const UiTheme &theme, const BuiltInAssets &assets, IRandomSeeds &seeds,
                                   PlayResultSlot *recordedResults, ToastStack *toasts)
    : launchRequest_(request), role_(CreateSongSelectRole(purpose)), options_(options), texts_(texts), assets_(assets), seeds_(seeds),
      library_(library),
      selection_(library_->Selection()),
      view_(visuals, selection_, role_->Features(), texts, options, skin, theme,
            PlayRecordDatabasePath(assets.ExecutableDirectory())),
      osuImport_(assets), play_(workers), editor_(workers),
      recordedResults_(recordedResults), exportParts_{workers, texts, skin, theme, visuals},
      export_(visuals, texts, skin, theme, Borrowed<ToastStack>(toasts))
{
}
MusicSelectScene::~MusicSelectScene() = default;

void MusicSelectScene::Initialize(const EngineServices &services)
{
    // The title normally started the scan already; a direct entry (smoke routes) starts it here.
    library_->Initialize(*services.audio);
    view_.Initialize(services);
    export_.Initialize(services);
}
void MusicSelectScene::BeginScene()
{
    library_->LoadFavorites();
    // Initialize started the first load. Re-entry sees songs added, removed or edited since the last scan.
    if (!firstEntry_)
        library_->CheckSongsFolder();
    firstEntry_ = false;
    library_->EnterDifficulties();
    view_.RebuildVisibleSongs();
    active_ = true;
    keepPlaybackOnExit_ = false;
    view_.SetVisible(true);
    if (recordedResults_ != nullptr)
        view_.ShowSavedRecord(recordedResults_->TakeSave());
    // Back from a completed play's result: its music goes on here, still at its rate, and repeats from the preview.
    if (recordedResults_ != nullptr)
        if (std::optional<ContinuingMusic> music = recordedResults_->TakeMusic())
        {
            // The music volume may have changed (Alt+wheel) during the play or the result screen.
            library_->Player().SetVolumeScale(options_->Values().volumes.Music());
            library_->Player().Adopt(std::move(*music));
        }
    library_->SyncStart(SongLibrary::Screen::SongSelect);
    // A song that failed to open is tried again on entry, not on every frame.
    if (library_->Player().TrackFailed())
        library_->Player().RestartTrack();
}
void MusicSelectScene::EndScene() noexcept
{
    active_ = false;
    library_->LeaveDifficulties();
    CancelLaunches();
    export_.Stop();
    if (!keepPlaybackOnExit_)
        library_->ReleaseAudio();
    keepPlaybackOnExit_ = false;
    view_.SetVisible(false);
}
void MusicSelectScene::Update(const UpdateContext &context, SceneManager &scenes)
{
    if (library_->SongsRootsChanged())
        RefreshCatalog();
    // Back from another program (Explorer deleting or restoring songs): the list follows what changed. During an osu!
    // import the request waits and is answered once the import ends, whatever its result.
    else if (context.cameToFront)
        library_->CheckSongsFolder();
    if (!osuImport_.Busy() && library_->PollSongsFolderCheck())
        CatalogScanStarted();
    PollOsuImport();
    if (!view_.HoldsPress(context.input) && library_->PollCatalog())
        view_.ShowReadSongs();
    // A play or an editor being opened has the PC to itself.
    ShowDifficulties(library_->UpdateDifficulties(context.deltaSeconds, !LaunchBusy()));
    view_.FollowDifficulty(library_->Difficulties().Details());
    export_.Update();
    view_.ShowExport(export_.Progress());
    // Under the question the screen goes on but takes no input.
    const bool asking = export_.Asking();
    auto command = asking ? view_.Update(InputState{}, context.deltaSeconds)
                          : view_.Update(context.input, context.deltaSeconds);
    // A start copies the options when it is asked for. Opening what changes them while its chart still opens drops it,
    // so a play never begins with the options from before the change.
    if (view_.OptionsOpen())
        CancelLaunches();
    library_->UpdatePlayback(context.deltaSeconds, SongLibrary::Screen::SongSelect);
    const auto *focused = library_->FocusedSong();
    const bool focusedHeard = focused != nullptr && focused->audioPath == library_->Player().CurrentTrack();
    view_.SetNowPlaying(focusedHeard && library_->Player().State().IsPlaying());
    // A command or a load that requested a Scene change ends this Update, so a second one cannot follow it.
    if (asking && UpdateQuestion(context.input, scenes))
        return;
    if (command && Perform(std::move(*command), scenes))
        return;
    if (PollPatternLoad(scenes) || PollEditorLoad(scenes))
        return;
    static_cast<void>(PollRecordOpen(scenes));
}
void MusicSelectScene::ShowDifficulties(const SongDifficulties::Change change)
{
    if (change == SongDifficulties::Change::List)
        view_.RelistInPlace();
    if (change != SongDifficulties::Change::None)
        view_.RefreshDifficulties();
}
bool MusicSelectScene::Perform(SongSelectCommand::Any command, SceneManager &scenes)
{
    if (export_.Running() && std::visit(LeavesScreen{}, command))
    {
        leaving_ = std::move(command);
        export_.Ask();
        return false;
    }
    return std::visit([&](auto &kind) { return Run(kind, scenes); }, command);
}
bool MusicSelectScene::UpdateQuestion(const InputState &input, SceneManager &scenes)
{
    if (!export_.Answer(input).value_or(false))
        return false;
    export_.Stop();
    return Perform(std::move(leaving_), scenes);
}
bool MusicSelectScene::Run(SongSelectCommand::ExportAuto &command, SceneManager &)
{
    auto launch = SelectedPlayRequest(command.options);
    if (!launch)
        return false;
    launch->playOptions.autoPlay = true;
    launch->difficulty = library_->Difficulties().NumberWith(*selection_.SelectedPattern(), launch->playOptions);
    const auto &home = assets_.ExecutableDirectory();
    auto play = std::make_unique<AutoPlayed>(exportParts_.workers, *launch);
    export_.Start({exportParts_, std::move(*launch), LocalOffsetFilePath(home), GameVideoDirectory(home)}, std::move(play));
    return false;
}
bool MusicSelectScene::Run(SongSelectCommand::CancelExport &, SceneManager &)
{
    export_.Stop();
    return false;
}
bool MusicSelectScene::Run(SongSelectCommand::ShowDifficulty &, SceneManager &)
{
    view_.OpenDifficulty(library_->Difficulties());
    return false;
}
bool MusicSelectScene::Run(SongSelectCommand::Back &, SceneManager &scenes)
{
    keepPlaybackOnExit_ = role_->KeepsMusicOnBack();
    if (!scenes.ChangeScene(LogoSceneId))
        FailContract("Failed to return to the title Scene."); // Scenes are registered at startup.
    return true;
}
bool MusicSelectScene::Run(SongSelectCommand::Launch &, SceneManager &)
{
    if (LaunchBusy())
        return false;
    if (auto request = SelectedPlayRequest(selection_.CurrentPlayOptions()))
        role_->Launch(*this, std::move(*request));
    return false;
}
bool MusicSelectScene::Run(SongSelectCommand::ConvertOsu &, SceneManager &)
{
    if (selection_.CatalogLoading() || osuImport_.Busy())
        return false;
    library_->ReleaseAudio();
    auto chosen = SelectOsuFolder(*texts_);
    if (auto *problem = std::get_if<std::string>(&chosen))
    {
        selection_.SetLaunchError(SongSelectionState::LaunchErrorKind::Pattern, std::move(*problem));
        view_.RefreshSelectionPresentation();
        return false;
    }
    if (const auto &folder = std::get<std::optional<std::filesystem::path>>(chosen))
        StartOsuScan(*folder, *folder);
    return false;
}
bool MusicSelectScene::Run(SongSelectCommand::ImportListed &command, SceneManager &)
{
    const bool busy = selection_.CatalogLoading() || osuImport_.Busy();
    if (busy || LaunchBusy() || command.files.empty())
        return false;
    library_->ReleaseAudio();
    const auto folder = command.files.front().parent_path();
    StartOsuScan(folder, std::move(command.files));
    return false;
}
void MusicSelectScene::StartOsuScan(const std::filesystem::path &folder, OsuImportSource source)
{
    osuImportFolder_ = folder.filename().native();
    // The scan converts into a temporary folder; Songs changes only after the user chose.
    osuImport_.StartScan(std::move(source), options_->SongsRoot());
    selection_.SetCatalogLoading(true);
    selection_.ClearLaunchError();
    view_.RebuildVisibleSongs();
}
void MusicSelectScene::PollOsuImport()
{
    // The panel shows the running step; its Cancel stops the converter at once (risk report item 9).
    if (const auto progress = osuImport_.Progress())
    {
        view_.ShowOsuProgress(osuImportFolder_, *progress);
        if (view_.TakeOsuCancel())
            osuImport_.Cancel();
    }
    if (auto scan = osuImport_.PollScan())
        FinishOsuScan(std::move(*scan));
    if (const auto choice = view_.TakeOsuImportChoice())
        std::visit([this](const auto &answer) { AnswerOsuImport(answer); }, *choice);
    if (const auto result = osuImport_.PollPlacement())
        FinishOsuImport(*result);
}
void MusicSelectScene::ShowImportAlert(const char *messageKey, const std::string &detail)
{
    ShowErrorAlert("MusicSelect.importFailedTitle", messageKey, detail);
}
void MusicSelectScene::ShowErrorAlert(const char *titleKey, const char *messageKey, const std::string_view detail)
{
    view_.ShowAlert({AlertKind::Error, std::wstring(texts_->Get(titleKey)), std::wstring(texts_->Get(messageKey)),
                      DecodeDisplayText(detail), {{std::wstring(texts_->Get("Alert.ok")), true}}});
}
void MusicSelectScene::FinishOsuScan(OsuImportScan scan)
{
    // Nothing reached Songs yet, so the song cards only unlock again.
    view_.HideOsuProgress();
    selection_.SetCatalogLoading(false);
    view_.RebuildVisibleSongs();
    std::visit([this](auto &end) { ShowOsuScan(std::move(end)); }, scan);
}
void MusicSelectScene::ShowOsuScan(std::vector<OsuImportDifficulty> difficulties)
{
    view_.OpenOsuImportPanel(osuImportFolder_, std::move(difficulties));
}
void MusicSelectScene::ShowOsuScan(const std::string &problem)
{
    osuImport_.Discard();
    ShowImportAlert("MusicSelect.importFailedMessage", problem);
}
void MusicSelectScene::ShowOsuScan(OsuScanCancelled)
{
    osuImport_.Discard();
}
void MusicSelectScene::AnswerOsuImport(OsuImportCancelled)
{
    osuImport_.Discard();
}
void MusicSelectScene::AnswerOsuImport(const OsuImportChosen &choice)
{
    osuImport_.StartPlacement(choice.indices);
    selection_.SetCatalogLoading(true);
    view_.RebuildVisibleSongs();
}
void MusicSelectScene::FinishOsuImport(const OsuImportResult &result)
{
    view_.HideOsuProgress();
    // Imported difficulties appear in the list without a completion message; failures and charts that may differ
    // from their osu! map are told.
    if (result.firstPlaced)
    {
        // The list moves to the first imported difficulty as soon as the new scan lists it (CONV-01.13), in the folder
        // it was placed in when another one was shown.
        view_.ShowImportFolder();
        selection_.FocusWhenListed(result.firstPlaced->music, result.firstPlaced->pattern);
        RefreshCatalog();
    }
    else
    {
        selection_.SetCatalogLoading(false);
        view_.RebuildVisibleSongs();
    }
    if (auto alert = OsuImportAlert(result, *texts_))
        view_.ShowAlert(std::move(*alert));
}
bool MusicSelectScene::Run(SongSelectCommand::CreateDifficulty &, SceneManager &scenes)
{
    if (selection_.CatalogLoading() || LaunchBusy())
        return false;
    const auto *const focused = selection_.FocusedSong();
    if (focused == nullptr)
        return false;
    const auto &song = *focused;
    const auto &texts = *selection_.FocusedTexts();
    library_->ReleaseAudio();
    // No file exists until the editor's Create; leaving before it leaves the song unchanged.
    GameplayLaunchRequest request{{}, {}, AudioPathOf(song), "Taiko", texts.title, L""};
    request.globalOffsetMs = options_->Values().globalOffsetMs;
    request.volumes = options_->Values().volumes;
    request.musicLoading = options_->Values().musicLoading;
    request.songsRoot = song.songsRoot;
    request.songArtist = ShownArtist(texts.artist);
    request.editorNewDifficulty = std::make_shared<const SongCatalogEntry>(song);
    selection_.ClearLaunchError();
    launchRequest_.Set(std::move(request));
    if (!scenes.ChangeScene(EditorSceneId))
        FailContract("Failed to enter the editor scene.");
    return true;
}
bool MusicSelectScene::Run(SongSelectCommand::EditPattern &, SceneManager &)
{
    if (LaunchBusy())
        return false;
    if (auto request = SelectedLaunchRequest())
        StartEditor(std::move(*request));
    return false;
}
void MusicSelectScene::StartPlay(GameplayLaunchRequest request)
{
    selection_.ClearLaunchError();
    play_.Start(std::move(request));
}
void MusicSelectScene::StartEditor(GameplayLaunchRequest request)
{
    selection_.ClearLaunchError();
    editor_.Start(std::move(request));
}
bool MusicSelectScene::LaunchBusy() const noexcept
{
    const bool loading = play_.Busy() || editor_.Busy();
    return loading || osuImport_.Busy() || record_.Busy();
}
void MusicSelectScene::CancelLaunches() noexcept
{
    play_.Cancel();
    editor_.Cancel();
    record_.Cancel();
}
bool MusicSelectScene::Run(SongSelectCommand::DeleteFiles &command, SceneManager &)
{
    if (osuImport_.Busy())
        return false;
    // The preview holds the song's audio open until its clips are released; the list scans Songs again afterwards.
    library_->CloseSongFiles();
    CancelLaunches();
    if (const auto problem = TryRecyclePaths(command.deletion.paths))
        ShowErrorAlert("SongMenu.deleteFailedTitle", "SongMenu.deleteFailedMessage", *problem);
    RefreshCatalog();
    return false;
}
bool MusicSelectScene::Run(SongSelectCommand::OpenFolder &command, SceneManager &)
{
    if (const auto problem = TryOpenFolderInExplorer(command.folder))
        ShowErrorAlert("SongMenu.openFolderFailedTitle", "SongMenu.openFolderFailedMessage", *problem);
    return false;
}
void MusicSelectScene::Render(const RenderContext &)
{
}
void MusicSelectScene::OnResize(std::uint32_t width, std::uint32_t height)
{
    view_.OnResize(width, height);
    export_.OnResize();
}
void MusicSelectScene::Shutdown() noexcept
{
    CancelLaunches();
    export_.Shutdown();
    library_->Shutdown();
    view_.Shutdown();
}

std::optional<GameplayLaunchRequest> MusicSelectScene::SelectedLaunchRequest(std::string *patternName)
{
    const auto *const focused = selection_.FocusedSong();
    const auto *const selected = selection_.SelectedPattern();
    if (focused == nullptr || selected == nullptr)
    {
        return std::nullopt;
    }
    const auto &song = *focused;
    const auto &pattern = *selected;

    // Validate every entry route before a Scene factory can reject the request.
    if (!IsSupportedPlayGameMode(pattern.pattern.mode))
    {
        selection_.SetLaunchError(SongSelectionState::LaunchErrorKind::UnsupportedMode,
                                   pattern.pattern.mode);
        view_.RefreshSelectionPresentation();
        return std::nullopt;
    }
    if (patternName)
        *patternName = pattern.pattern.name;

    const auto &texts = *selection_.FocusedTexts();
    GameplayLaunchRequest request = LaunchRequestOf(song, pattern);
    request.songTitle = texts.title;
    request.patternCreator = MakerName(pattern, selection_.Notation());
    request.globalOffsetMs = options_->Values().globalOffsetMs;
    request.localOffsetMs = LocalOffsetStore(LocalOffsetFilePath(assets_.ExecutableDirectory())).Get(request.Chart());
    request.volumes = options_->Values().volumes;
    request.musicLoading = options_->Values().musicLoading;
    request.patternTitle = PatternName(pattern, selection_.Notation());
    request.restartKey = options_->Values().restartKey;
    request.skipKey = options_->Values().skipKey;
    request.keyBeamOpacity = options_->Values().keyBeamOpacity;
    request.backgroundBrightness = options_->Values().backgroundBrightness;
    request.songsRoot = song.songsRoot;
    request.backgroundPath = pattern.backgroundPath;
    request.backgroundOffsetX = pattern.pattern.backgroundOffsetX;
    request.backgroundOffsetY = pattern.pattern.backgroundOffsetY;
    request.songArtist = ShownArtist(texts.artist);
    if (const auto keys = options_->Values().modeKeys.find(request.mode); keys != options_->Values().modeKeys.end())
        request.inputKeys = keys->second;
    return request;
}

std::optional<GameplayLaunchRequest> MusicSelectScene::SelectedPlayRequest(const ChosenPlayOptions &options)
{
    auto request = SelectedLaunchRequest();
    if (request)
        request->playOptions = OptionsForPlay(options, seeds_);
    return request;
}

bool MusicSelectScene::SelectionStillIs(const GameplayLaunchRequest &request) const
{
    const auto *const pattern = selection_.SelectedPattern();
    return pattern != nullptr && pattern->patternPath == request.patternPath;
}

bool MusicSelectScene::PollPatternLoad(SceneManager &scenes)
{
    // Navigation remains responsive. A different selection cancels this launch.
    auto loaded = play_.Poll([this](const GameplayLaunchRequest &request) { return SelectionStillIs(request); });
    if (!loaded)
        return false;
    if (const auto *const problem = std::get_if<std::string>(&loaded->result))
    {
        selection_.SetLaunchError(SongSelectionState::LaunchErrorKind::Pattern, *problem);
        view_.RefreshSelectionPresentation();
        return false;
    }
    launchRequest_.SetValidated(std::move(loaded->request), std::get<PreparedPlay>(std::move(loaded->result)));
    if (!scenes.ChangeScene(RhythmTestSceneId))
        FailContract("Failed to enter transient gameplay.");
    return true;
}

bool MusicSelectScene::PollEditorLoad(SceneManager &scenes)
{
    auto loaded = editor_.Poll([this](const GameplayLaunchRequest &request) { return SelectionStillIs(request); });
    if (!loaded)
        return false;
    if (const auto *problem = std::get_if<std::string>(&loaded->result))
    {
        // The same error line as a chart that does not play.
        selection_.SetLaunchError(SongSelectionState::LaunchErrorKind::Pattern, *problem);
        view_.RefreshSelectionPresentation();
        return false;
    }
    launchRequest_.SetValidatedDocument(std::move(loaded->request),
                                        std::get<std::unique_ptr<IEditorDocument>>(std::move(loaded->result)));
    if (!scenes.ChangeScene(EditorSceneId))
        FailContract("Failed to enter the editor scene.");
    return true;
}

bool MusicSelectScene::Run(SongSelectCommand::OpenRecord &command, SceneManager &)
{
    // One record at a time, and not while a play or the editor is starting.
    if (recordedResults_ == nullptr || LaunchBusy())
        return false;
    std::string patternName;
    auto request = SelectedLaunchRequest(&patternName);
    if (!request)
        return false;
    // The result shows the record's options and its Retry plays them, so the number is of the record's Accelerate.
    request->difficulty = library_->Difficulties().NumberWith(*selection_.SelectedPattern(), command.record.options);
    record_.Start(std::move(*request), PlayRecordDatabasePath(assets_.ExecutableDirectory()), std::move(command.record),
                  std::move(patternName));
    return false;
}

bool MusicSelectScene::PollRecordOpen(SceneManager &scenes)
{
    auto finished = record_.Poll();
    if (!finished)
        return false;
    if (const auto *problem = std::get_if<std::string>(&*finished))
    {
        ShowErrorAlert("Records.openFailedTitle", "Records.openFailedMessage", *problem);
        return false;
    }
    auto &opened = std::get<RecordLaunch::Opened>(*finished);
    // Retry plays the selected pattern, like Retry after a play.
    launchRequest_.Set(std::move(opened.request));
    recordedResults_->PutRecorded(std::move(opened.result), std::move(opened.record));
    if (!scenes.ChangeScene(ResultSceneId))
        FailContract("Failed to open the record's result.");
    return true;
}

void MusicSelectScene::RefreshCatalog()
{
    if (library_->RefreshCatalog())
        CatalogScanStarted();
}
void MusicSelectScene::CatalogScanStarted()
{
    CancelLaunches();
    if (active_)
        view_.RebuildVisibleSongs();
}

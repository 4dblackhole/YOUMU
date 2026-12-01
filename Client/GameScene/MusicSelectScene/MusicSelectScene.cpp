#include "MusicSelectScene.h"
#include "App/AssetPaths.h"
#include "App/GameDataPaths.h"
#include "Records/LocalOffsetStore.h"
#include "Records/PlayRecordStore.h"
#include "Catalog/SongLayout.h"
#include "GameFlow/SongDeletion.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "Mode/PlayGameModeFactory.h"
#include "Submodules/MusicSelectView.h"
#include "GameFlow/SongLibrary.h"
#include "Submodules/SongSelectionText.h"
#include <chrono>
#include <stdexcept>
#include <utility>

using namespace PhantomCore;

using namespace song_select;

namespace
{
    [[nodiscard]] SongLibrary &RequireLibrary(const std::shared_ptr<SongLibrary> &library)
    {
        if (!library)
            throw std::invalid_argument("Song select requires a song library.");
        return *library;
    }
}

MusicSelectScene::MusicSelectScene(ScreenVisual2DManager &visuals,
                                   std::shared_ptr<SongLibrary> library,
                                   std::shared_ptr<GameplayLaunchStore> request, ChartLoadWorkers &workers,
                                   SongSelectPurpose purpose,
                                   TextCatalog &texts, OptionSettings &options, SkinSetSelection &skin,
                                   const UiFonts &fonts, const BuiltInAssets &assets,
                                   RecordedResultHandler openRecordedResult)
    : launchRequest_(std::move(request)), purpose_(purpose), options_(options), texts_(texts), assets_(assets),
      library_(std::move(library)), selection_(RequireLibrary(library_).Selection()),
      view_(std::make_unique<MusicSelectView>(visuals, selection_, purpose, texts, options, skin, fonts,
                                              PlayRecordDatabasePath(assets.ExecutableDirectory()))),
      osuImport_(assets), patternLoader_(workers), editorLoader_(workers),
      openRecordedResult_(std::move(openRecordedResult))
{
}
MusicSelectScene::~MusicSelectScene() = default;

void MusicSelectScene::Initialize(const EngineServices &services)
{
    if (!launchRequest_)
        throw std::invalid_argument("Lobby requires a gameplay launch request.");
    // The title normally started the scan already; a direct entry (smoke routes) starts it here.
    library_->Initialize(services.audio);
    view_->Initialize(services);
}
void MusicSelectScene::BeginScene()
{
    library_->LoadFavorites();
    // Initialize started the first load. Re-entry still observes user edits.
    if (!firstEntry_ && !osuImport_.Busy())
    {
        RefreshCatalog();
    }
    firstEntry_ = false;
    view_->RebuildVisibleSongs();
    active_ = true;
    keepPlaybackOnExit_ = false;
    view_->SetVisible(true);
    // A song that failed to open is tried again on entry, not on every frame.
    if (library_->Player().TrackFailed())
        library_->Player().RestartTrack();
}
void MusicSelectScene::EndScene() noexcept
{
    active_ = false;
    CancelLaunches();
    if (!keepPlaybackOnExit_)
        library_->ReleaseAudio();
    keepPlaybackOnExit_ = false;
    view_->SetVisible(false);
}
void MusicSelectScene::Update(const UpdateContext &context, SceneManager &scenes)
{
    if (library_->SongsRootChanged())
        RefreshCatalog();
    PollOsuImport();
    if (library_->PollCatalog())
        view_->RefreshCatalogPresentation();
    const auto command = view_->Update(context.input, context.deltaSeconds);
    library_->UpdatePlayback(context.deltaSeconds, SongLibrary::Screen::SongSelect);
    // Length appears once the focused song's audio has opened.
    std::optional<std::uint64_t> duration;
    const auto *focused = library_->FocusedSong();
    const bool focusedHeard = focused != nullptr && focused->audioPath == library_->Player().CurrentTrack();
    if (focusedHeard)
        duration = library_->Player().State().DurationMicroseconds();
    view_->SetNowPlaying(focusedHeard && library_->Player().State().IsPlaying());
    if (duration != selection_.selectedDurationMicroseconds_)
    {
        selection_.selectedDurationMicroseconds_ = duration;
        view_->RefreshSelectionPresentation();
    }
    if (command == SongSelectCommand::Back)
    {
        // The game song select hands its song back to the title; the editor's own library stops.
        keepPlaybackOnExit_ = purpose_ == SongSelectPurpose::Gameplay;
        if (!scenes.ChangeScene(LogoSceneId))
            throw std::runtime_error("Failed to return to the title Scene.");
    }
    else if (command == SongSelectCommand::Launch)
        StartSelectedPattern();
    else if (command == SongSelectCommand::CreateDifficulty)
    {
        if (CreateDifficulty(scenes))
            return;
    }
    else if (command == SongSelectCommand::ConvertOsu)
        ConvertOsu();
    else if (command == SongSelectCommand::OpenRecord)
        OpenRecord();
    else if (command == SongSelectCommand::EditPattern)
        OpenSelectedInEditor();
    else if (command == SongSelectCommand::DeleteFiles)
        DeleteApproved();
    else if (command == SongSelectCommand::OpenFolder)
        OpenSongFolder();
    if (command == SongSelectCommand::Back)
        return;
    // A load that requested a Scene change ends this Update, so a second one cannot follow it.
    if (PollPatternLoad(scenes) || PollEditorLoad(scenes))
        return;
    static_cast<void>(PollRecordOpen(scenes));
}
void MusicSelectScene::ConvertOsu()
{
    if (purpose_ != SongSelectPurpose::Editor || selection_.catalogLoading_ || osuImport_.Busy()) return;
    library_->ReleaseAudio();
    try
    {
        if (auto folder = SelectOsuFolder(texts_))
        {
            osuImportFolder_ = folder->filename().native();
            // The scan converts into a temporary folder; Songs changes only after the user chose.
            osuImport_.StartScan(*folder, library_->CatalogRoot());
            selection_.catalogLoading_ = true;
            selection_.ClearLaunchError();
            view_->RebuildVisibleSongs();
        }
    }
    catch (const std::exception &error)
    {
        selection_.SetLaunchError(SongSelectionState::LaunchErrorKind::Pattern, error.what());
        view_->RefreshSelectionPresentation();
    }
}
void MusicSelectScene::PollOsuImport()
{
    // The panel shows the running step; its Cancel stops the converter at once (risk report item 9).
    if (const auto progress = osuImport_.Progress())
    {
        view_->ShowOsuProgress(osuImportFolder_, *progress);
        if (view_->TakeOsuCancel())
            osuImport_.Cancel();
    }
    if (auto scan = osuImport_.PollScan())
        ShowOsuScan(std::move(*scan));
    if (const auto choice = view_->TakeOsuImportChoice())
        AnswerOsuImport(*choice);
    if (const auto result = osuImport_.PollPlacement())
        FinishOsuImport(*result);
}
void MusicSelectScene::ShowImportAlert(const char *messageKey, const std::string &detail)
{
    view_->ShowAlert({AlertKind::Error, std::wstring(texts_.Get("MusicSelect.importFailedTitle")),
                      std::wstring(texts_.Get(messageKey)), DecodeDisplayText(detail),
                      {{std::wstring(texts_.Get("Alert.ok")), true}}});
}
void MusicSelectScene::ShowOsuScan(OsuImportScan scan)
{
    // Nothing reached Songs yet, so the song cards only unlock again.
    view_->HideOsuProgress();
    selection_.catalogLoading_ = false;
    view_->RebuildVisibleSongs();
    if (scan.cancelled)
    {
        osuImport_.Discard();
        return;
    }
    if (scan.success)
    {
        view_->OpenOsuImportPanel(osuImportFolder_, std::move(scan.difficulties));
        return;
    }
    osuImport_.Discard();
    ShowImportAlert("MusicSelect.importFailedMessage", scan.message);
}
void MusicSelectScene::AnswerOsuImport(const OsuImportChoice &choice)
{
    if (!choice.import)
    {
        osuImport_.Discard();
        return;
    }
    osuImport_.StartPlacement(choice.indices);
    selection_.catalogLoading_ = true;
    view_->RebuildVisibleSongs();
}
void MusicSelectScene::FinishOsuImport(const EditorOsuImportResult &result)
{
    view_->HideOsuProgress();
    // Imported difficulties appear in the list without a completion message.
    if (result.changed)
        RefreshCatalog();
    else
    {
        selection_.catalogLoading_ = false;
        view_->RebuildVisibleSongs();
    }
    // The alert carries one line per difficulty that failed; a Cancel alone is no failure.
    if (!result.success && !result.message.empty())
        ShowImportAlert(result.changed ? "MusicSelect.importPartialMessage" : "MusicSelect.importFailedMessage",
                        result.message);
}
bool MusicSelectScene::CreateDifficulty(SceneManager &scenes)
{
    // The editor song select's + and both song selects' right-click menus start a new difficulty.
    if (selection_.catalogLoading_ || LaunchBusy())
        return false;
    if (selection_.focusedSongPosition_ >= selection_.visibleSongIndices_.size())
        return false;
    const auto &song = selection_.catalog_.songs[selection_.visibleSongIndices_[selection_.focusedSongPosition_]];
    library_->ReleaseAudio();
    // No file exists until the editor's Create; leaving before it leaves the song unchanged.
    GameplayLaunchRequest request{{}, {}, song.audioPath, "Taiko", SongTitle(song, selection_.notation_), L""};
    request.globalOffsetMs = options_.Values().globalOffsetMs;
    request.volumes = options_.Values().volumes;
    request.songsRoot = library_->CatalogRoot();
    request.songArtist = SongArtist(song, selection_.notation_);
    request.editorNewDifficulty = std::make_shared<const SongCatalogEntry>(song);
    selection_.ClearLaunchError();
    launchRequest_->Set(std::move(request));
    if (!scenes.ChangeScene(EditorSceneId))
        throw std::runtime_error("Failed to enter the editor scene.");
    return true;
}
void MusicSelectScene::OpenSelectedInEditor()
{
    if (LaunchBusy())
        return;
    if (auto request = SelectedLaunchRequest())
        StartEditorLoad(std::move(*request));
}
void MusicSelectScene::StartEditorLoad(GameplayLaunchRequest request)
{
    selection_.ClearLaunchError();
    pendingEditorLaunch_ = request;
    editorLoader_.Start(std::move(request));
}
bool MusicSelectScene::LaunchBusy() const noexcept
{
    const bool loading = patternLoader_.Busy() || editorLoader_.Busy();
    return loading || osuImport_.Busy() || recordOpen_.valid();
}
void MusicSelectScene::CancelLaunches() noexcept
{
    pendingLaunch_.reset();
    patternLoader_.Cancel();
    pendingEditorLaunch_.reset();
    editorLoader_.Cancel();
    // A record still loading is dropped when its worker finishes.
    pendingRecordLaunch_.reset();
}
void MusicSelectScene::DeleteApproved()
{
    auto deletion = view_->TakeApprovedDeletion();
    if (!deletion || osuImport_.Busy())
        return;
    // The preview may hold the song's audio open; the list scans Songs again afterwards.
    library_->ReleaseAudio();
    CancelLaunches();
    try
    {
        RecyclePaths(deletion->paths);
    }
    catch (const std::exception &error)
    {
        view_->ShowAlert({AlertKind::Error, std::wstring(texts_.Get("SongMenu.deleteFailedTitle")),
                          std::wstring(texts_.Get("SongMenu.deleteFailedMessage")), DecodeDisplayText(error.what()),
                          {{std::wstring(texts_.Get("Alert.ok")), true}}});
    }
    RefreshCatalog();
}
void MusicSelectScene::OpenSongFolder()
{
    const auto folder = view_->TakeFolderToOpen();
    if (!folder)
        return;
    try
    {
        OpenFolderInExplorer(*folder);
    }
    catch (const std::exception &error)
    {
        view_->ShowAlert({AlertKind::Error, std::wstring(texts_.Get("SongMenu.openFolderFailedTitle")),
                          std::wstring(texts_.Get("SongMenu.openFolderFailedMessage")), DecodeDisplayText(error.what()),
                          {{std::wstring(texts_.Get("Alert.ok")), true}}});
    }
}
void MusicSelectScene::Render(const RenderContext &)
{
}
void MusicSelectScene::OnResize(std::uint32_t width, std::uint32_t height)
{
    view_->OnResize(width, height);
}
void MusicSelectScene::Shutdown() noexcept
{
    CancelLaunches();
    library_->Shutdown();
    view_->Shutdown();
}

std::optional<GameplayLaunchRequest> MusicSelectScene::SelectedLaunchRequest(std::string *patternName)
{
    if (selection_.focusedSongPosition_ >= selection_.visibleSongIndices_.size())
    {
        return std::nullopt;
    }
    const auto &song =
        selection_.catalog_
            .songs[selection_.visibleSongIndices_[selection_.focusedSongPosition_]];
    if (song.patterns.empty() || selection_.selectedPatternIndex_ >= song.patterns.size())
    {
        return std::nullopt;
    }
    const auto &pattern = song.patterns[selection_.selectedPatternIndex_];

    // Validate every entry route before a Scene factory can reject the request.
    if (!IsSupportedPlayGameMode(pattern.pattern.mode))
    {
        selection_.SetLaunchError(SongSelectionState::LaunchErrorKind::UnsupportedMode,
                                   pattern.pattern.mode);
        view_->RefreshSelectionPresentation();
        return std::nullopt;
    }
    if (patternName)
        *patternName = pattern.pattern.name;

    GameplayLaunchRequest request{
        pattern.patternPath, pattern.effectPath,
        song.audioPath,      pattern.pattern.mode,
        SongTitle(song, selection_.notation_), MakerName(pattern, selection_.notation_)};
    request.globalOffsetMs = options_.Values().globalOffsetMs;
    request.localOffsetMs = LocalOffsetStore(LocalOffsetFilePath(assets_.ExecutableDirectory())).Get(pattern.patternPath);
    request.volumes = options_.Values().volumes;
    request.patternTitle = PatternName(pattern, selection_.notation_);
    request.restartKey = options_.Values().restartKey;
    request.keyBeamOpacity = options_.Values().keyBeamOpacity;
    request.backgroundBrightness = options_.Values().backgroundBrightness;
    request.playOptions = selection_.playOptions_;
    request.songsRoot = library_->CatalogRoot();
    request.backgroundPath =
        SongLayout::BackgroundPathOfPattern(pattern.patternPath, pattern.pattern.backgroundFile);
    request.backgroundOffsetX = pattern.pattern.backgroundOffsetX;
    request.backgroundOffsetY = pattern.pattern.backgroundOffsetY;
    request.songArtist = SongArtist(song, selection_.notation_);
    if (const auto keys = options_.Values().modeKeys.find(request.mode); keys != options_.Values().modeKeys.end())
        request.inputKeys = keys->second;
    return request;
}

void MusicSelectScene::StartSelectedPattern()
{
    if (LaunchBusy())
        return;
    auto selected = SelectedLaunchRequest();
    if (!selected)
        return;
    if (purpose_ == SongSelectPurpose::Editor)
    {
        StartEditorLoad(std::move(*selected));
        return;
    }
    selection_.ClearLaunchError();
    pendingLaunch_ = *selected;
    patternLoader_.Start(std::move(*selected));
}

bool MusicSelectScene::SelectionStillIs(const GameplayLaunchRequest &request) const
{
    const auto position = selection_.focusedSongPosition_;
    const auto &indices = selection_.visibleSongIndices_;
    if (position >= indices.size())
        return false;
    const auto &song = selection_.catalog_.songs[indices[position]];
    const auto pattern = selection_.selectedPatternIndex_;
    return pattern < song.patterns.size() && song.patterns[pattern].patternPath == request.patternPath;
}

bool MusicSelectScene::PollPatternLoad(SceneManager &scenes)
{
    // Navigation remains responsive. A different selection cancels this launch.
    if (pendingLaunch_ && !SelectionStillIs(*pendingLaunch_))
    {
        patternLoader_.Cancel();
        pendingLaunch_.reset();
        return false;
    }
    auto loaded = patternLoader_.Poll();
    if (!loaded || !pendingLaunch_)
        return false;
    auto request = std::move(*pendingLaunch_);
    pendingLaunch_.reset();
    if (!loaded->Succeeded())
    {
        selection_.SetLaunchError(SongSelectionState::LaunchErrorKind::Pattern,
            loaded->diagnostics.empty() ? std::string{} : loaded->diagnostics.front().message);
        view_->RefreshSelectionPresentation();
        return false;
    }
    launchRequest_->SetValidated(std::move(request), std::move(loaded->session));
    if (!scenes.ChangeScene(RhythmTestSceneId))
        throw std::runtime_error("Failed to enter transient gameplay.");
    return true;
}

bool MusicSelectScene::PollEditorLoad(SceneManager &scenes)
{
    if (pendingEditorLaunch_ && !SelectionStillIs(*pendingEditorLaunch_))
    {
        editorLoader_.Cancel();
        pendingEditorLaunch_.reset();
        return false;
    }
    auto loaded = editorLoader_.Poll();
    if (!loaded || !pendingEditorLaunch_)
        return false;
    auto request = std::move(*pendingEditorLaunch_);
    pendingEditorLaunch_.reset();
    if (!loaded->document)
    {
        // The same error line as a chart that does not play.
        selection_.SetLaunchError(SongSelectionState::LaunchErrorKind::Pattern, loaded->error);
        view_->RefreshSelectionPresentation();
        return false;
    }
    launchRequest_->SetValidatedDocument(std::move(request), std::move(loaded->document));
    if (!scenes.ChangeScene(EditorSceneId))
        throw std::runtime_error("Failed to enter the editor scene.");
    return true;
}

void MusicSelectScene::OpenRecord()
{
    auto record = view_->TakeOpenedRecord();
    // One record at a time, and not while a play or the editor is starting.
    if (!record || !openRecordedResult_ || LaunchBusy())
        return;
    std::string patternName;
    pendingRecordLaunch_ = SelectedLaunchRequest(&patternName);
    if (!pendingRecordLaunch_)
        return;
    // Retry repeats the recorded play: its options, Random seed included.
    pendingRecordLaunch_->playOptions = record->options;
    recordOpen_ = std::async(std::launch::async,
                             [database = PlayRecordDatabasePath(assets_.ExecutableDirectory()), record = std::move(*record),
                              name = std::move(patternName)]() mutable
                             {
                                 const PhantomCore::BackgroundWork work("open record");
                                 record.detail = PlayRecordStore(database).LoadDetail(record.id);
                                 return record.LoadResult(std::move(name));
                             });
}

bool MusicSelectScene::PollRecordOpen(SceneManager &scenes)
{
    if (!recordOpen_.valid() || recordOpen_.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
        return false;
    auto request = std::exchange(pendingRecordLaunch_, std::nullopt);
    std::unique_ptr<IPlayResult> result;
    try
    {
        result = recordOpen_.get();
    }
    catch (const std::exception &error)
    {
        view_->ShowAlert({AlertKind::Error, std::wstring(texts_.Get("Records.openFailedTitle")),
                          std::wstring(texts_.Get("Records.openFailedMessage")), DecodeDisplayText(error.what()),
                          {{std::wstring(texts_.Get("Alert.ok")), true}}});
        return false;
    }
    if (!request)
        return false;
    // Retry plays the selected pattern, like Retry after a play.
    launchRequest_->Set(std::move(*request));
    openRecordedResult_(std::move(result));
    if (!scenes.ChangeScene(ResultSceneId))
        throw std::runtime_error("Failed to open the record's result.");
    return true;
}

void MusicSelectScene::RefreshCatalog()
{
    if (!library_->RefreshCatalog()) return;
    CancelLaunches();
    if (active_)
        view_->RebuildVisibleSongs();
}

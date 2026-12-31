#pragma once
#include "PhantomCore.h"
#include "Difficulty/SongDifficulties.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "GameFlow/PlayResultSlot.h"
#include "GameFlow/RandomSeeds.h"
#include "Submodules/SongSelectRole.h"
#include "Texts/TextCatalog.h"
#include "App/OptionSettings.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiTheme.h"
#include "YOUMUAssets.h"
#include "Submodules/EditorDocumentLoader.h"
#include "Submodules/OsuImport.h"
#include "Submodules/MusicSelectView.h"
#include "Submodules/OsuImportPanel.h"
#include "Submodules/PendingLaunch.h"
#include "Submodules/RecordLaunch.h"
#include "Submodules/SongSelectCommand.h"
#include "GameFlow/PlaySessionLoader.h"
#include "VideoExport/ScreenExport.h"
#include <memory>
#include <optional>
#include <string>
#include <string_view>

class SongLibrary;
class SongSelectionState;

class MusicSelectScene final : public PhantomCore::GameScene, private ISongSelectLaunches
{
  public:
    explicit MusicSelectScene(PhantomCore::ScreenVisual2DManager &screenVisuals,
                              // The game client's song library (shared with the title for game song select) and
                              // launch store, which outlive every Scene.
                              SongLibrary &library,
                              GameplayLaunchStore &launchRequest,
                              // The game client's chart load workers (they outlive every Scene).
                              ChartLoadWorkers &workers,
                              SongSelectPurpose purpose,
                              TextCatalog &texts,
                              OptionSettings &options,
                              // The game client's skin selection and UI theme; they outlive every Scene.
                              SkinSetSelection &skin,
                              const UiTheme &theme,
                              // wWinMain's built-in assets (data files, the osu! converter); they outlive the game
                              // client and so every Scene.
                              const BuiltInAssets &assets,
                              // The game client's: the Random seeds of plays whose options name none.
                              IRandomSeeds &seeds,
                              // Where an opened record's result goes for the result screen (shown again, never saved
                              // again), and where the save of a play's record and the music a completed play left
                              // playing wait: the game client's, which outlives every Scene. Null for editor song select.
                              PlayResultSlot *recordedResults = nullptr,
                              // The game client's corner toasts, which tell how the MP4 of an auto play ended. Null for
                              // editor song select, which makes none.
                              ToastStack *toasts = nullptr);

    ~MusicSelectScene() override;

    void Initialize(const PhantomCore::EngineServices &services) override;
    void BeginScene() override;
    void EndScene() noexcept override;
    void Update(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes) override;
    void Render(const PhantomCore::RenderContext &context) override;
    void OnResize(std::uint32_t width, std::uint32_t height) override;
    void Shutdown() noexcept override;
    // Whether an MP4 is being made and whether the screen asks before it is left, for regression tests.
    [[nodiscard]] bool Exporting() const noexcept { return export_.Running(); }
    [[nodiscard]] bool AsksToLeave() const noexcept { return export_.Asking(); }

  private:
    // The launch request for the selected pattern (and its chart name), or none when nothing
    // playable is selected; an unsupported mode shows its error. It has no play options yet: a play takes the chosen
    // ones (SelectedPlayRequest), a record its own (RecordLaunch), and the editor reads none.
    std::optional<GameplayLaunchRequest> SelectedLaunchRequest(std::string *patternName = nullptr);
    // The same request with the options one play of it has, its Random seed drawn when none is chosen. Every play this
    // screen starts and every auto play it makes a video of gets its options here.
    std::optional<GameplayLaunchRequest> SelectedPlayRequest(const ChosenPlayOptions &options);
    // GO and Edit both open the selected chart on a worker first; a chart that does not open stays here
    // with its error. At most one launch (play, editor, record) is in flight, and one Update requests at most one
    // Scene change: every path that requested one returns from Update at once.
    void StartPlay(GameplayLaunchRequest request) override;
    void StartEditor(GameplayLaunchRequest request) override;
    [[nodiscard]] bool LaunchBusy() const noexcept;
    void CancelLaunches() noexcept;
    // Whether song select still shows the pattern a finished load was started for.
    [[nodiscard]] bool SelectionStillIs(const GameplayLaunchRequest &request) const;
    // What the view asked for. Leaving the screen while an MP4 is made asks first. True as for Run.
    // Shows what the measured difficulties changed.
    void ShowDifficulties(SongDifficulties::Change change);
    [[nodiscard]] bool Perform(SongSelectCommand::Any command, PhantomCore::SceneManager &scenes);
    // The question before the screen is left takes this frame's input; true as for Run.
    [[nodiscard]] bool UpdateQuestion(const PhantomCore::InputState &input, PhantomCore::SceneManager &scenes);
    // What each command of the view does. True when it requested a Scene change, which ends this Update.
    [[nodiscard]] bool Run(SongSelectCommand::Back &, PhantomCore::SceneManager &scenes);
    [[nodiscard]] bool Run(SongSelectCommand::Launch &, PhantomCore::SceneManager &);
    // The editor song select's + and both song selects' right-click menus start a new difficulty.
    [[nodiscard]] bool Run(SongSelectCommand::CreateDifficulty &, PhantomCore::SceneManager &scenes);
    [[nodiscard]] bool Run(SongSelectCommand::ConvertOsu &, PhantomCore::SceneManager &);
    [[nodiscard]] bool Run(SongSelectCommand::ImportListed &command, PhantomCore::SceneManager &);
    // A clicked record: its detail loads on a worker, then the result screen opens with Back and
    // Retry (the selected pattern), without saving the record again.
    [[nodiscard]] bool Run(SongSelectCommand::OpenRecord &command, PhantomCore::SceneManager &);
    // Right-click menu: Edit opens the selected difficulty in the editor (game song select too),
    // a confirmed delete goes to the Recycle Bin and Open folder shows the song folder.
    [[nodiscard]] bool Run(SongSelectCommand::EditPattern &, PhantomCore::SceneManager &);
    [[nodiscard]] bool Run(SongSelectCommand::DeleteFiles &command, PhantomCore::SceneManager &);
    [[nodiscard]] bool Run(SongSelectCommand::OpenFolder &command, PhantomCore::SceneManager &);
    // Play options: an MP4 of the selected chart's auto play with these options, made while the screen goes on.
    [[nodiscard]] bool Run(SongSelectCommand::ExportAuto &command, PhantomCore::SceneManager &);
    [[nodiscard]] bool Run(SongSelectCommand::CancelExport &, PhantomCore::SceneManager &);
    [[nodiscard]] bool Run(SongSelectCommand::ShowDifficulty &, PhantomCore::SceneManager &);
    [[nodiscard]] bool PollRecordOpen(PhantomCore::SceneManager &scenes);
    // `folder` is the one the list window names.
    void StartOsuScan(const std::filesystem::path &folder, OsuImportSource source);
    void PollOsuImport();
    void FinishOsuScan(OsuImportScan scan);
    // How a scan ended, and what the user answered to its list.
    void ShowOsuScan(std::vector<OsuImportDifficulty> difficulties);
    void ShowOsuScan(const std::string &problem);
    void ShowOsuScan(OsuScanCancelled);
    void AnswerOsuImport(const OsuImportChosen &choice);
    void AnswerOsuImport(OsuImportCancelled);
    void FinishOsuImport(const OsuImportResult &result);
    void ShowImportAlert(const char *messageKey, const std::string &detail);
    // An error alert with an OK button; detail is UTF-8.
    void ShowErrorAlert(const char *titleKey, const char *messageKey, std::string_view detail);
    void RefreshCatalog();
    // A scan of the Songs folder started: a launch waiting on the old list is cancelled.
    void CatalogScanStarted();
    [[nodiscard]] bool PollPatternLoad(PhantomCore::SceneManager &scenes);
    [[nodiscard]] bool PollEditorLoad(PhantomCore::SceneManager &scenes);
    // style-allow(reference-member): ClientLogic: no engine dependency (the game client's, see the constructor)
    GameplayLaunchStore &launchRequest_;
    const std::unique_ptr<const ISongSelectRole> role_; // Declared before view_, which takes its features.
    // The game client's; the engine's Shutdown destroys the Scenes before its members, and no destructor here uses
    // them.
    PhantomCore::Borrowed<OptionSettings> options_;
    PhantomCore::Borrowed<TextCatalog> texts_;
    // style-allow(reference-member): domain type: no anchor (wWinMain's; it outlives the game client)
    const BuiltInAssets &assets_;
    // style-allow(reference-member): ClientLogic: no engine dependency (the game client's, see the constructor)
    IRandomSeeds &seeds_;
    // The game client's: game song select borrows the one the title also borrows, editor song select its own.
    PhantomCore::Borrowed<SongLibrary> library_;
    SongSelectionState &selection_; // style-allow(reference-member): ClientLogic: no engine dependency
    MusicSelectView view_;
    bool active_{};
    bool firstEntry_{true};
    // Returning to the title keeps the song playing; every other exit silences it.
    bool keepPlaybackOnExit_{};
    OsuImport osuImport_;
    std::wstring osuImportFolder_; // Name of the folder being imported from, for the list's heading.
    PendingLaunch<PlaySessionLoader> play_;
    PendingLaunch<EditorDocumentLoader> editor_;
    PhantomCore::Borrowed<PlayResultSlot> recordedResults_; // See the constructor.
    RecordLaunch record_;
    const OffscreenReplay::Parts exportParts_; // The game client's (see the constructor).
    ScreenExport export_;
    SongSelectCommand::Any leaving_; // What was asked for; read only while the question is open.
};

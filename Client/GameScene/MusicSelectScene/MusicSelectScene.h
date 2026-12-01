#pragma once
#include "PhantomCore.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "GameFlow/PlayResultSlot.h"
#include "Submodules/SongSelectPurpose.h"
#include "Texts/TextCatalog.h"
#include "App/OptionSettings.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "YOUMUAssets.h"
#include "Submodules/EditorDocumentLoader.h"
#include "Submodules/EditorOsuImport.h"
#include "Submodules/OsuImportPanel.h"
#include "GameFlow/PlaySessionLoader.h"
#include "Mode/Results/IPlayResult.h"
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

class MusicSelectView;
class SongLibrary;
class SongSelectionState;

class MusicSelectScene final : public PhantomCore::GameScene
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
                              // The game client's skin selection and fonts; they outlive every Scene.
                              SkinSetSelection &skin,
                              const UiFonts &fonts,
                              // wWinMain's built-in assets (data files, the osu! converter); they outlive the game
                              // client and so every Scene.
                              const BuiltInAssets &assets,
                              // Where an opened record's result goes for the result screen (shown again, never saved
                              // again): the game client's, which outlives every Scene. Null when this song select
                              // opens no record (editor song select).
                              PlayResultSlot *recordedResults = nullptr);

    ~MusicSelectScene() override;

    void Initialize(const PhantomCore::EngineServices &services) override;
    void BeginScene() override;
    void EndScene() noexcept override;
    void Update(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes) override;
    void Render(const PhantomCore::RenderContext &context) override;
    void OnResize(std::uint32_t width, std::uint32_t height) override;
    void Shutdown() noexcept override;

  private:
    // The launch request for the selected pattern (and its chart name), or none when nothing
    // playable is selected; an unsupported mode shows its error.
    std::optional<GameplayLaunchRequest> SelectedLaunchRequest(std::string *patternName = nullptr);
    // Play and the editor both open the selected chart on a worker first; a chart that does not open stays here
    // with its error. At most one launch (play, editor, record) is in flight, and one Update requests at most one
    // Scene change: every path that requested one returns from Update at once.
    void StartSelectedPattern();
    void StartEditorLoad(GameplayLaunchRequest request);
    [[nodiscard]] bool LaunchBusy() const noexcept;
    void CancelLaunches() noexcept;
    // Whether song select still shows the pattern a finished load was started for.
    [[nodiscard]] bool SelectionStillIs(const GameplayLaunchRequest &request) const;
    // A clicked record: its detail loads on a worker, then the result screen opens with Back and
    // Retry (the selected pattern), without saving the record again.
    void OpenRecord();
    [[nodiscard]] bool PollRecordOpen(PhantomCore::SceneManager &scenes);
    [[nodiscard]] bool CreateDifficulty(PhantomCore::SceneManager &scenes);
    // Right-click menu: Edit opens the selected difficulty in the editor (game song select too),
    // a confirmed delete goes to the Recycle Bin and Open folder shows the song folder.
    void OpenSelectedInEditor();
    void DeleteApproved();
    void OpenSongFolder();
    void ConvertOsu();
    void PollOsuImport();
    void ShowOsuScan(OsuImportScan scan);
    void AnswerOsuImport(const OsuImportChoice &choice);
    void FinishOsuImport(const EditorOsuImportResult &result);
    void ShowImportAlert(const char *messageKey, const std::string &detail);
    // An error alert with an OK button; detail is UTF-8.
    void ShowErrorAlert(const char *titleKey, const char *messageKey, std::string_view detail);
    void RefreshCatalog();
    [[nodiscard]] bool PollPatternLoad(PhantomCore::SceneManager &scenes);
    [[nodiscard]] bool PollEditorLoad(PhantomCore::SceneManager &scenes);
    GameplayLaunchStore &launchRequest_; // The game client's (see the constructor).
    const SongSelectPurpose purpose_;
    // The game client's; the engine's Shutdown destroys the Scenes before its members, and no destructor here uses
    // them.
    OptionSettings &options_;
    TextCatalog &texts_;
    const BuiltInAssets &assets_; // wWinMain's; it outlives the game client.
    // The game client's: game song select borrows the one the title also borrows, editor song select its own.
    SongLibrary &library_;
    SongSelectionState &selection_;
    std::unique_ptr<MusicSelectView> view_;
    bool active_{};
    bool firstEntry_{true};
    // Returning to the title keeps the song playing; every other exit silences it.
    bool keepPlaybackOnExit_{};
    EditorOsuImport osuImport_;
    std::wstring osuImportFolder_; // Name of the osu! song folder being imported, for the list's heading.
    PlaySessionLoader patternLoader_;
    std::optional<GameplayLaunchRequest> pendingLaunch_;
    EditorDocumentLoader editorLoader_;
    std::optional<GameplayLaunchRequest> pendingEditorLaunch_;
    PlayResultSlot *recordedResults_{}; // See the constructor.
    std::future<std::unique_ptr<IPlayResult>> recordOpen_;
    std::optional<GameplayLaunchRequest> pendingRecordLaunch_;
};

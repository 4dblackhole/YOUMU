#pragma once
#include "PhantomCore.h"
#include "App/BuildConfiguration.h"
#include "App/OptionSettings.h"
#include "GameFlow/PlayResultSlot.h"
#include "Presentation/LiveWindow.h"
#include "IResultLaunch.h"
#include "Mode/Results/IPlayResult.h"
#include "Presentation/UiAlert.h"
#include "Presentation/UiErrorLine.h"
#include "Presentation/UiTheme.h"
#include "Records/RecordWriter.h"
#include "Submodules/IResultView.h"
#include "Texts/TextCatalog.h"
#include "Records/PlayRecordStore.h"
#include "VideoExport/ScreenExport.h"
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
class IResultView;
// The music a completed play left playing, which the result screen keeps going: the game client's slot that holds it
// and its options (the music volume). Both outlive every Scene; null when there is no such music (tests, records). The
// slot also takes the save of this result's record, for song select.
struct ResultMusic
{
    // The game client's; they outlive every Scene.
    PhantomCore::Borrowed<PlayResultSlot> slot;
    PhantomCore::Borrowed<const OptionSettings> options;
};
// What the result screen's MP4 export needs: what it plays with (none for a result without a replay), the record the
// result was opened from (none for a play that just ended, whose result has its replay itself) and the game client's
// corner toasts, which tell how it ended and outlive every Scene; null in tests.
struct ResultVideo
{
    std::optional<ReplayExport::Source> source;
    std::optional<PlayRecord> record;
    PhantomCore::Borrowed<ToastStack> toasts;
};
class ResultScene final : public PhantomCore::GameScene
{
  public:
    // skin, theme: the game client's, which outlive every Scene. records: the game client's record writer,
    // which also outlives every Scene; the save is queued there, so leaving this Scene never waits for it.
    ResultScene(std::unique_ptr<IPlayResult> result, PhantomCore::ScreenVisual2DManager &visuals,
                const TextCatalog &texts, const SkinSetSelection &skin, const UiTheme &theme, RecordWriter &records,
                ResultViewContext context = {}, std::unique_ptr<IResultLaunch> retry = {}, ResultMusic music = {},
                std::unique_ptr<IResultLaunch> replay = {}, ResultVideo video = {});
    ~ResultScene() override;
    void Initialize(const PhantomCore::EngineServices &services) override;
    void BeginScene() override;
    void EndScene() noexcept override;
    void Update(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes) override;
    void Render(const PhantomCore::RenderContext &context) override;
    void OnResize(std::uint32_t width, std::uint32_t height) override;
    void Shutdown() noexcept override;
    // The bottom bar's record line: a failed save shows in every build; saving and saved are developer information and
    // show only in Debug builds (the alert reports a failure, the line only names it).
    static constexpr bool ShowsSavedRecord = build_configuration::IsDebug;
    // The record line, for regression tests; null when this result saves nothing.
    [[nodiscard]] const PhantomCore::Visual2DNode *RecordStatusLine() const noexcept { return recordStatus_.Get(); }
    // The record failure alert, for regression tests.
    [[nodiscard]] const UiAlert &RecordAlert() const noexcept
    {
        return *recordAlert_;
    }
    // Whether an MP4 is being made and whether the screen asks before it is left, for regression tests.
    [[nodiscard]] bool Exporting() const noexcept { return export_.Running(); }
    [[nodiscard]] bool AsksToLeave() const noexcept { return export_.Asking(); }
    // The line that says why a Retry or a Replay did not start, for regression tests.
    [[nodiscard]] const UiErrorLine &LaunchError() const noexcept
    {
        return launchError_;
    }

  private:
    void StartRecordWrite();
    void PollRecordWrite();
    void UpdateRecordStatus();
    void UpdateRecordAlert(const PhantomCore::InputState &input);
    // What a press on the screen asks for. Leaving while an MP4 is made asks first.
    void Perform(const ResultCommand::Any &command, PhantomCore::SceneManager &scenes);
    void UpdateQuestion(const PhantomCore::InputState &input, PhantomCore::SceneManager &scenes);
    void Run(ResultCommand::Export, PhantomCore::SceneManager &);
    void Run(ResultCommand::CancelExport, PhantomCore::SceneManager &);
    void Run(ResultCommand::Retry, PhantomCore::SceneManager &scenes);
    void Run(ResultCommand::Replay, PhantomCore::SceneManager &scenes);
    void Run(ResultCommand::Back, PhantomCore::SceneManager &scenes);
    // What a button starts and how the error line names it when it does not.
    struct Launch
    {
        std::unique_ptr<IResultLaunch> run; // Null when its button is off.
        std::string_view failedKey;
        bool loading{}; // From the button until it entered the play Scene or failed; never both at once.

        void Cancel() noexcept;
    };
    void Start(Launch &launch, PhantomCore::SceneManager &scenes);
    // True while a launch loads or after it requested the play Scene; this Update then ends.
    [[nodiscard]] bool AdvanceLaunches(PhantomCore::SceneManager &scenes, double deltaSeconds);
    [[nodiscard]] bool Advance(Launch &launch, PhantomCore::SceneManager &scenes, double deltaSeconds);

    // The view observes immutable data owned by this Scene, or by the replay that took it along. It is destroyed first.
    std::unique_ptr<IPlayResult> result_;
    std::unique_ptr<IResultView> view_;
    Launch retry_, replay_;
    PhantomCore::Borrowed<RecordWriter> records_;
    ResultMusic music_; // See the constructor.
    // The queued save of this result; empty when there is nothing to save. Polled each Update.
    std::shared_ptr<const RecordSave> recordWrite_;
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    PhantomCore::Borrowed<const SkinSetSelection> skin_; // The game client's; it outlives every Scene.
    PhantomCore::Borrowed<const UiTheme> theme_;         // The same.
    PhantomCore::Borrowed<const UiFonts> fonts_;         // theme_'s.
    PhantomCore::ScreenCanvasHandle recordStatusCanvas_;
    // recordStatusCanvas_'s; Shutdown forgets it before releasing it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> recordStatus_;
    std::optional<std::filesystem::path> recordPath_; // None when the result saves nothing.
    // Why the last finished save failed; none while saving or after it kept the record.
    std::optional<std::string> recordError_;
    // A failed save asks on the record status Canvas, above the result, until it is answered.
    std::optional<UiAlert> recordAlert_; // On recordStatusCanvas_; a result that saves nothing has none.
    PhantomCore::Visual2DInputRouter recordAlertInput_;
    UiErrorLine launchError_;
    LiveWindow window_;
    ResultVideo video_; // See the constructor.
    // The MP4 being made and the question before the screen is left; it reads result_, so it is declared after it.
    ScreenExport export_;
    ResultCommand::Any leaving_; // What was asked for; read only while the question is open.
};

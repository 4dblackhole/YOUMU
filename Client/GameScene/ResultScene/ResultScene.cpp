#include "ResultScene.h"
#include "Presentation/NodeParts.h"
#include "Presentation/UiCanvas.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "Submodules/ResultViewFactory.h"
#include "Contract/ContractFailure.h"
#include "Records/PlayRecordStore.h"
#include "Texts/Utf8Text.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiFonts.h"
#include <Windows.h>
using namespace PhantomCore;

namespace
{
    // Order of the record failure alert's buttons: Close (Esc) then Retry (Enter).
    constexpr std::size_t RetryButton = 1;
    // The save line in the bottom bar, right after the Back block.
    constexpr Rect RecordStatusBounds{156, 0, 560, 64};
    constexpr float RecordStatusFontSize = 13;

    // SQLite reports UTF-8; standard library errors may use the system code page.
    std::wstring DecodeError(const std::string &text)
    {
        return utf8_text::ToDisplay(text);
    }
} // namespace

ResultScene::ResultScene(std::unique_ptr<IPlayResult> result,
                         ScreenVisual2DManager &visuals, const TextCatalog &texts, const SkinSetSelection &skin,
                         const UiTheme &theme, RecordWriter &records, ResultViewContext context,
                         std::unique_ptr<IResultLaunch> retry, const ResultMusic music,
                         std::unique_ptr<IResultLaunch> replay, ResultVideo video)
    : result_(std::move(result)), retry_{std::move(retry), "Result.retryFailed"},
      replay_{std::move(replay), "Result.replayFailed"}, records_(records), music_(music), visuals_(visuals),
      texts_(texts),
      skin_(skin), theme_(theme), fonts_(theme.Fonts()),
      launchError_(visuals, skin, theme.Fonts()), video_(std::move(video)),
      export_(visuals, texts, skin, theme, video_.toasts), leaving_(ResultCommand::Back{})
{
    if (!result_)
        FailContract("Result Scene requires a play result.");
    recordPath_ = context.recordDatabase;
    if (recordPath_)
        StartRecordWrite();
    context.canRetry = context.canRetry && retry_.run != nullptr;
    context.canReplay = replay_.run != nullptr;
    context.canExport = video_.source.has_value();
    view_ = CreateResultView(*result_, visuals, texts, skin, theme, std::move(context));
}
ResultScene::~ResultScene() = default;
void ResultScene::StartRecordWrite()
{
    recordError_.reset();
    recordWrite_ = records_->Enqueue(*recordPath_, PlayRecord::From(*result_));
    if (music_.slot != nullptr)
        music_.slot->PutSave(recordWrite_);
}
void ResultScene::Initialize(const EngineServices &services)
{
    view_->Initialize(services);
    window_.Borrow(*services.window);
    export_.Initialize(services);
    if (!recordPath_)
        return;
    recordStatusCanvas_ = visuals_->CreateOwnedCanvas({ui_canvas::ReferenceSize, CanvasScaleMode::FixedHeight});
    auto &canvas = ui_node::RequireCanvas(recordStatusCanvas_);
    recordStatus_ = CreateLabel(canvas.AnchorNode(Anchor::BottomLeft), RecordStatusBounds,
        std::wstring(texts_->Get("Records.saving")), "Result.RecordStatus");
    auto &text = *recordStatus_->GetComponent<TextVisualComponent>();
    text.SetFontSize(RecordStatusFontSize); text.SetTextColor(ui_colors::theme::Caption);
    recordStatus_->SetVisible(ShowsSavedRecord);
    recordAlert_.emplace(canvas, *skin_, *theme_, visuals_.Get());
}
void ResultScene::BeginScene()
{
    view_->SetVisible(true);
    static_cast<void>(recordStatusCanvas_.SetVisible(true));
}
void ResultScene::EndScene() noexcept
{
    retry_.Cancel();
    replay_.Cancel();
    launchError_.Hide();
    view_->SetVisible(false);
    static_cast<void>(recordStatusCanvas_.SetVisible(false));
    export_.CloseQuestion();
}
void ResultScene::PollRecordWrite()
{
    if (!recordWrite_ || !recordWrite_->Finished())
        return;
    recordError_ = recordWrite_->Error();
    recordWrite_.reset();
    if (!recordError_ || !recordAlert_)
        return;
    // The status line only says the record was not kept; the alert names the file and the cause.
    recordAlert_->Show({AlertKind::Error, std::wstring(texts_->Get("Records.saveFailedTitle")),
                       std::wstring(texts_->Get("Records.saveFailedMessage")),
                       recordPath_.value_or(std::filesystem::path{}).wstring() + L"\n" + DecodeError(*recordError_),
                       {{std::wstring(texts_->Get("Alert.close")), false, false, true},
                        {std::wstring(texts_->Get("Alert.retry")), true}}});
}
void ResultScene::UpdateRecordStatus()
{
    if (!recordStatus_)
        return;
    auto &text = *recordStatus_->GetComponent<TextVisualComponent>();
    const bool saving = recordWrite_ != nullptr;
    // A failed save shows in every build; saving and saved only in Debug builds.
    recordStatus_->SetVisible(recordError_.has_value() || ShowsSavedRecord);
    // Compared as a view, so an unchanged line costs no string each frame.
    const auto status = texts_->Get(saving ? "Records.saving"
                                   : recordError_ ? "Records.saveError" : "Records.saved");
    if (text.Text() == status)
        return;
    // Saved is green, a failed save red; the result itself stays on screen.
    text.SetTextColor(saving ? ui_colors::theme::Caption
                      : recordError_ ? ui_colors::theme::Danger : ui_colors::theme::Ok);
    text.SetFont(fonts_->Text(status));
    text.SetText(std::wstring(status));
}
void ResultScene::UpdateRecordAlert(const InputState &input)
{
    if (AnswerAlert(*recordAlert_, *recordStatusCanvas_.Get(), recordAlertInput_, window_.Pixels(), input) == RetryButton)
        StartRecordWrite();
}
void ResultScene::Perform(const ResultCommand::Any &command, SceneManager &scenes)
{
    const bool aboutExport = std::holds_alternative<ResultCommand::Export>(command) ||
                             std::holds_alternative<ResultCommand::CancelExport>(command);
    if (!export_.Running() || aboutExport)
    {
        std::visit([&](const auto kind) { Run(kind, scenes); }, command);
        return;
    }
    leaving_ = command;
    export_.Ask();
}
void ResultScene::UpdateQuestion(const InputState &input, SceneManager &scenes)
{
    if (!export_.Answer(input).value_or(false))
        return;
    export_.Stop();
    view_->ShowExport(std::nullopt);
    Perform(leaving_, scenes);
}
void ResultScene::Run(ResultCommand::Export, SceneManager &)
{
    if (!video_.source)
        return;
    const auto &source = *video_.source;
    export_.Start(source, std::make_unique<RecordedPlay>(source.parts.workers, *result_, video_.record,
                                                         source.launch.effectPath));
    view_->ShowExport(export_.Progress());
}
void ResultScene::Run(ResultCommand::CancelExport, SceneManager &)
{
    export_.Stop();
    view_->ShowExport(std::nullopt);
}
void ResultScene::Update(const UpdateContext &context, SceneManager &scenes)
{
    // The played song goes on: its YME effects ease back and it follows the music volume (Alt+wheel).
    if (music_.slot != nullptr && music_.options != nullptr)
        music_.slot->UpdateMusic(context.deltaSeconds, music_.options->Values().volumes.Music());
    PollRecordWrite();
    export_.Update();
    view_->ShowExport(export_.Progress());
    if (recordAlert_ && recordAlert_->IsOpen())
    {
        UpdateRecordAlert(context.input);
        UpdateRecordStatus();
        // Behind the alert the result keeps animating but takes no input.
        static_cast<void>(view_->Update(InputState{}, context.deltaSeconds));
        return;
    }
    UpdateRecordStatus();
    if (export_.Asking())
    {
        static_cast<void>(view_->Update(InputState{}, context.deltaSeconds));
        UpdateQuestion(context.input, scenes);
        return;
    }
    if (AdvanceLaunches(scenes, context.deltaSeconds))
        return;
    if (const auto command = view_->Update(context.input, context.deltaSeconds))
        Perform(*command, scenes);
}
void ResultScene::Run(ResultCommand::Retry, SceneManager &scenes)
{
    Start(retry_, scenes);
}
void ResultScene::Run(ResultCommand::Replay, SceneManager &scenes)
{
    Start(replay_, scenes);
}
void ResultScene::Start(Launch &launch, SceneManager &scenes)
{
    if (launch.run == nullptr)
        return;
    launchError_.Hide();
    launch.loading = true;
    static_cast<void>(Advance(launch, scenes, 0.0));
}
void ResultScene::Launch::Cancel() noexcept
{
    if (loading)
        run->Cancel();
    loading = false;
}
bool ResultScene::AdvanceLaunches(SceneManager &scenes, const double deltaSeconds)
{
    if (retry_.loading)
        return Advance(retry_, scenes, deltaSeconds);
    return replay_.loading && Advance(replay_, scenes, deltaSeconds);
}
void ResultScene::Run(ResultCommand::Back, SceneManager &scenes)
{
    if (!scenes.ChangeScene(LobbySceneId))
        FailContract("Failed to return from Result to song select.");
}
bool ResultScene::Advance(Launch &launch, SceneManager &scenes, const double deltaSeconds)
{
    const auto progress = launch.run->Advance(scenes, result_);
    switch (progress.state) // style-allow(enum-switch): closed, the three outcomes of one call, handled where they arrive.
    {
    case IResultLaunch::Progress::State::Loading:
        // The result keeps animating but takes no input while the chart opens.
        static_cast<void>(view_->Update(InputState{}, deltaSeconds));
        return true;
    case IResultLaunch::Progress::State::Entered:
        launch.loading = false;
        return true;
    case IResultLaunch::Progress::State::Failed:
        break;
    }
    launch.loading = false;
    const auto window = window_.Size();
    launchError_.Present({std::wstring(texts_->Get(launch.failedKey)), {}, DecodeError(progress.error)},
                         window.width,
                         window.height);
    return false;
}
void ResultScene::Render(const RenderContext &)
{
}
void ResultScene::OnResize(std::uint32_t width, std::uint32_t height)
{
    recordAlertInput_.InvalidateHitTest();
    export_.OnResize();
    launchError_.OnResize(width, height);
    view_->OnResize(width, height);
}
void ResultScene::Shutdown() noexcept
{
    // Before the view and the result it reads.
    export_.Shutdown();
    window_.Release();
    if (auto *canvas = recordStatusCanvas_.Get())
        recordAlertInput_.Reset(*canvas);
    recordAlert_.reset();
    retry_.Cancel();
    replay_.Cancel();
    launchError_.Shutdown();
    recordStatus_.Reset();
    recordStatusCanvas_.Reset();
    view_->Shutdown();
}

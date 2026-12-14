#include "ResultScene.h"
#include "Presentation/SceneWheel.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "Submodules/ResultViewFactory.h"
#include <stdexcept>
#include "Records/PlayRecordStore.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiFonts.h"
#include <Windows.h>
using namespace PhantomCore;

namespace
{
    // Order of the record failure alert's buttons: Close (Esc) then Retry (Enter).
    constexpr std::size_t RetryButton = 1;

    // SQLite reports UTF-8; standard library errors may use the system code page.
    std::wstring DecodeError(const std::string &text)
    {
        if (text.empty())
            return {};
        UINT codePage = CP_UTF8;
        DWORD flags = MB_ERR_INVALID_CHARS;
        int length = MultiByteToWideChar(codePage, flags, text.data(), static_cast<int>(text.size()), nullptr, 0);
        if (length <= 0)
        {
            codePage = CP_ACP;
            flags = 0;
            length = MultiByteToWideChar(codePage, flags, text.data(), static_cast<int>(text.size()), nullptr, 0);
        }
        if (length <= 0)
            return L"?";
        std::wstring result(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(codePage, flags, text.data(), static_cast<int>(text.size()), result.data(), length);
        return result;
    }
} // namespace

ResultScene::ResultScene(std::unique_ptr<IPlayResult> result,
                         ScreenVisual2DManager &visuals, const TextCatalog &texts, const SkinSetSelection &skin,
                         const UiTheme &theme, RecordWriter &records, ResultViewContext context,
                         std::unique_ptr<IResultLaunch> retry, const ResultMusic music,
                         std::unique_ptr<IResultLaunch> replay)
    : result_(std::move(result)), retry_{std::move(retry), "Result.retryFailed"},
      replay_{std::move(replay), "Result.replayFailed"}, records_(records), music_(music), visuals_(visuals),
      texts_(texts),
      skin_(skin), theme_(theme), fonts_(theme.Fonts()),
      launchError_(visuals, skin, theme.Fonts())
{
    if (!result_)
        throw std::invalid_argument("Result Scene requires a play result.");
    recordPath_ = context.recordDatabase;
    if (recordPath_)
        StartRecordWrite();
    context.canRetry = context.canRetry && retry_.run != nullptr;
    context.canReplay = replay_.run != nullptr;
    view_ = CreateResultView(*result_, visuals, texts, skin, theme, std::move(context));
}
ResultScene::~ResultScene() = default;
void ResultScene::StartRecordWrite()
{
    recordError_.reset();
    recordWrite_ =records_->Enqueue(*recordPath_, PlayRecord::From(*result_));
}
void ResultScene::Initialize(const EngineServices &services)
{
    view_->Initialize(services);
    window_.Borrow(services.window);
    if (!recordPath_)
        return;
    recordStatusCanvas_ = visuals_->CreateOwnedCanvas({{1280,720}, CanvasScaleMode::FixedHeight});
    auto *canvas = recordStatusCanvas_.Get();
    if (!canvas) throw std::runtime_error("Failed to create the record status canvas.");
    // Save line in the bottom bar, right after the Back block.
    recordStatus_ = CreateLabel(canvas->AnchorNode(Anchor::BottomLeft), {156, 0, 560, 64},
        std::wstring(texts_->Get("Records.saving")), "Result.RecordStatus");
    auto &text = *recordStatus_->GetComponent<TextVisualComponent>();
    text.SetFontSize(13); text.SetTextColor(ui_colors::theme::Caption);
    recordStatus_->SetVisible(ShowsSavedRecord);
    recordAlert_.emplace(*canvas, *skin_, *theme_, visuals_.Get());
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
    auto &canvas = *recordStatusCanvas_.Get();
    const auto point = input.IsMouseInsideWindow()
        ? MapScreenPointer({static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
                           window_.Pixels(), canvas)
        : std::nullopt;
    PointerInput pointer{};
    pointer.available = point.has_value();
    pointer.position = point.value_or(Point{});
    pointer.leftButtonDown = input.IsMouseButtonDown(MouseButton::Left);
    pointer.leftButtonPressed = input.WasMouseButtonPressed(MouseButton::Left);
    pointer.leftButtonReleased = input.WasMouseButtonReleased(MouseButton::Left);
    pointer.wheelDelta = SceneWheelDelta(input);
    recordAlertInput_.Process(canvas, pointer);
    recordAlert_->ProcessActions(canvas.TakeActions());
    if (recordAlert_->Update(input) == RetryButton)
        StartRecordWrite();
    if (!recordAlert_->IsOpen())
        recordAlertInput_.Reset(canvas);
}
void ResultScene::Update(const UpdateContext &context, SceneManager &scenes)
{
    // The played song goes on: its YME effects ease back and it follows the music volume (Alt+wheel).
    if (music_.slot != nullptr && music_.options != nullptr)
        music_.slot->UpdateMusic(context.deltaSeconds, music_.options->Values().volumes.Music());
    PollRecordWrite();
    if (recordAlert_ && recordAlert_->IsOpen())
    {
        UpdateRecordAlert(context.input);
        UpdateRecordStatus();
        // Behind the alert the result keeps animating but takes no input.
        static_cast<void>(view_->Update(InputState{}, context.deltaSeconds));
        return;
    }
    UpdateRecordStatus();
    if (AdvanceLaunches(scenes, context.deltaSeconds))
        return;
    if (const auto command = view_->Update(context.input, context.deltaSeconds))
        std::visit([&](const auto kind) { Run(kind, scenes); }, *command);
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
        throw std::runtime_error("Failed to return from Result to song select.");
}
bool ResultScene::Advance(Launch &launch, SceneManager &scenes, const double deltaSeconds)
{
    const auto progress = launch.run->Advance(scenes, result_);
    switch (progress.state)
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
    launchError_.OnResize(width, height);
    view_->OnResize(width, height);
}
void ResultScene::Shutdown() noexcept
{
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

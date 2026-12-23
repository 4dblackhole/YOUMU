#include "RhythmTestScene.h"
#include "Contract/ContractFailure.h"
#include "App/AssetPaths.h"
#include "Presentation/SkinVisualComponent.h"
#include "YOUMUAssets.h"
#include "App/GameDataPaths.h"
#include "App/OptionSettings.h"
#include "Records/LocalOffsetStore.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/DisplayText.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiFonts.h"
#include <cmath>
#include "GameFlow/YOUMUSceneIds.h"
#include "GameFlow/GameplaySessionController.h"
#include "GameFlow/Submodules/ReplayInputSource.h"
#include "Submodules/GameplayPauseMenu.h"
#include "Submodules/GameplayPresenter.h"
#include "Presentation/Gameplay/GameplaySupport.h"
#include "Texts/GameScene/RhythmTestScene/GameplayTexts.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <stdexcept>
#include <utility>
#include <variant>

using namespace PhantomCore;

namespace
{
    // The debug route plays its built-in chart from the default Songs folder when the request names none.
    GameplayLaunchRequest WithSongsRoot(GameplayLaunchRequest request, const BuiltInAssets &assets)
    {
        if (request.songsRoot.empty())
            request.songsRoot = assets.UserSongsRoot();
        return request;
    }

    [[nodiscard]] std::unique_ptr<IPlayInputSource> InputOf(ReplayScript &script)
    {
        return std::make_unique<ReplayInputSource>(ReplayPlayback(std::move(script.steps)),
                                                   PlayEnd{script.end, script.endReason});
    }

    constexpr float LoadingBarWidth = 420.0F;
    constexpr float LoadingBarHeight = 6.0F;

    // The sky-blue piece fills the bar from the left by the share of files ready (user decision 2026-11-25);
    // its gradient is revealed, not stretched.
    void FillLoadingBar(Visual2DNode *piece, const float fraction)
    {
        if (!piece)
            return;
        const float shown = std::clamp(fraction, 0.0F, 1.0F);
        piece->SetSize({LoadingBarWidth * shown, LoadingBarHeight});
        piece->GetComponent<SpriteVisualComponent>()->SetUvTransform({shown, 1.0F}, {});
    }
} // namespace

RhythmTestScene::RhythmTestScene(GameplayLaunchStore &request, AudioPlaybackManager &playback,
                                 ChartLoadWorkers &workers, ScreenVisual2DManager &visuals,
                                 const SkinSetSelection &skin, const UiTheme &theme, const BuiltInAssets &assets,
                                 const bool debug, const TextCatalog &texts, PlayResultSlot &results,
                                 OptionSettings &options)
    : RhythmTestScene(request, playback, workers, visuals, skin, theme, assets, debug, texts, results, &options)
{
}

RhythmTestScene::RhythmTestScene(GameplayLaunchStore &request, AudioPlaybackManager &playback,
                                 ChartLoadWorkers &workers, ScreenVisual2DManager &visuals,
                                 const SkinSetSelection &skin, const UiTheme &theme, const BuiltInAssets &assets,
                                 const bool debug, const TextCatalog &texts, PlayResultSlot &results)
    : RhythmTestScene(request, playback, workers, visuals, skin, theme, assets, debug, texts, results, nullptr)
{
}

RhythmTestScene::RhythmTestScene(GameplayLaunchStore &request,
                                 AudioPlaybackManager &playback, ChartLoadWorkers &workers,
                                 ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                                 const UiTheme &theme, const BuiltInAssets &assets, bool debug,
                                 const TextCatalog &texts,
                                 PlayResultSlot &results,
                                 OptionSettings *options)
    : results_(results), launch_(request.Snapshot()), replayLaunch_(request.TakeReplay()),
      background_(visuals, launch_.backgroundPath),
      controller_(WithSongsRoot(launch_, assets), playback, skin, workers, debug,
                  replayLaunch_ ? std::move(replayLaunch_->replay.session) : request.TakeValidatedSession(),
                  replayLaunch_ ? InputOf(replayLaunch_->replay.script) : nullptr),
      view_(visuals, texts, skin, theme.Fonts()), pauseMenu_(visuals, texts, skin, theme.Fonts()),
      visuals_(visuals), texts_(texts), skin_(skin), fonts_(theme.Fonts()), assets_(assets),
      appliedVolumes_(launch_.volumes), errorLine_(visuals, skin, theme.Fonts()), screenFade_(visuals),
      offsetNotice_(visuals, theme.Fonts()), loadingSettings_(visuals, texts, theme.Fonts()),
      skipButton_(visuals, skin), options_(options)
{
    if (replayLaunch_)
    {
        controller_.SetMusicLead(ReplayMusicLead(launch_, replayLaunch_->replay.script));
        replay_.emplace(*std::exchange(replayLaunch_, std::nullopt), visuals, theme, texts);
    }
    view_.ConfigureBackground(launch_.backgroundOffsetX, launch_.backgroundOffsetY);
    view_.ConfigureKeyBeamOpacity(launch_.keyBeamOpacity);
    view_.ConfigureBackgroundBrightness(launch_.backgroundBrightness);
    if (options_ != nullptr)
    {
        GameplayPauseChoice saved;
        saved.leadIn = RhythmDuration{std::int64_t{options_->Values().pauseResumeLeadInMs} * 1'000};
        saved.measures = static_cast<std::size_t>(options_->Values().pauseRewindMeasures);
        pauseMenu_.SetChoice(saved);
    }
}
RhythmTestScene::~RhythmTestScene() = default;
void RhythmTestScene::Initialize(const EngineServices &services)
{
    services_.emplace(services);
    auto &canvas = CreatePlayCanvas(*visuals_, loadingCanvas_);
    auto &root = canvas.AnchorNode(Anchor::Center);
    loadingBackdrop_ = CreateChartBackdrop(root, "Loading.Backdrop");
    loadingBackground_ = CreatePanel(root, {}, "Loading.Background");
    loadingBackground_->GetComponent<SpriteVisualComponent>()->SetTint({.94F, .97F, 1, 1});
    UpdateLoadingBackgroundLayout();
    // Attach song select's BG (the same window step, so the same handle) before the first loading frame, and
    // start a cold BG's read before the larger gameplay/audio preparation batch. The size is the Canvas's viewport (the
    // registry follows the window), as song select takes it.
    background_.Initialize(services.visual2DRendering, canvas.ViewportSize());
    UpdateBackground();
    // Redesigned loading screen (UI-02): one band across the screen introduces the song
    // and chart. The band is wider than any supported aspect so it always reaches both edges.
    const auto loadingImage = [this](const wchar_t *key)
    { return LeaseSkinImage(*visuals_, *skin_, Loading(*skin_, key)); };
    loadingImages_ = {loadingImage(L"Card"), loadingImage(L"BarTrack"), loadingImage(L"BarFill")};
    loadingCard_ = root.CreateChild("Loading.Card");
    auto &card = *loadingCard_;
    static_cast<void>(CreateSprite(card, {-2000, -80, 4000, 160}, loadingImages_.card.Get(), "Loading.TitlePlate"));
    auto &title = CreateLabel(card, {-608, 6, 1216, 40}, launch_.songTitle, "Loading.Song");
    // Chart line: name, difficulty value (a dash until a formula exists) and the chart creator.
    auto patternLine = launch_.patternTitle.empty() ? launch_.patternPath.stem().wstring() : launch_.patternTitle;
    patternLine += L" · " + std::wstring(display_text::NoValue);
    if (!launch_.patternCreator.empty())
        patternLine += L" · " + std::wstring(texts_->Get("Tooltips.chartBy")) + L" " + launch_.patternCreator;
    auto &pattern = CreateLabel(card, {-608, -22, 1216, 24}, patternLine, "Loading.Pattern");
    const auto style = [this](Visual2DNode &node, float size, std::uint16_t weight, Color color)
    {
        auto &text = *node.GetComponent<TextVisualComponent>();
        text.SetFont(fonts_->Text(text.Text()));
        text.SetFontSize(size);
        text.SetFontWeight(weight);
        text.SetHorizontalAlignment(TextAlignment::Center);
        text.SetTextColor(color);
    };
    style(title, 32, 900, ui_colors::theme::Ink);
    style(pattern, 16, 700, ui_colors::theme::Caption);
    // The bar fills with the share of files ready and stays full once they are.
    auto &bar = CreateSprite(card, {-LoadingBarWidth * .5F, -48, LoadingBarWidth, LoadingBarHeight},
                             loadingImages_.barTrack.Get(), "Loading.Bar");
    bar.SetClipRect({0, 0, LoadingBarWidth, LoadingBarHeight});
    loadingBarPiece_ =
        CreateSprite(bar, {0, 0, 0, LoadingBarHeight}, loadingImages_.barFill.Get(), "Loading.BarPiece");
    FillLoadingBar(loadingBarPiece_.Get(), 0.0F);
    static_cast<void>(PreparePresentation());
}
void RhythmTestScene::UpdateBackground()
{
    if (!services_ || !background_.Update())
        return;
    // A larger read replaced the image (its old handle is already released), so both screens take it now.
    if (loadingBackground_ != nullptr)
    {
        auto &sprite = *loadingBackground_->GetComponent<SpriteVisualComponent>();
        // The loading screen shows the background at the play screen's brightness.
        const float brightness = static_cast<float>(std::clamp(launch_.backgroundBrightness, 0, 100)) / 100.0F;
        sprite.SetTint({brightness, brightness, brightness, 1});
        sprite.SetImage(background_.Image());
        UpdateLoadingBackgroundLayout();
    }
    view_.SetBackgroundImage(background_.Image(), background_.ImageSize());
}
void RhythmTestScene::UpdateLoadingBackgroundLayout()
{
    if (!loadingBackground_ || !loadingCanvas_.Get()) return;
    const Point offset{static_cast<float>(launch_.backgroundOffsetX), static_cast<float>(launch_.backgroundOffsetY)};
    // Same rule as the play screen; without an image the plain panel fills the screen and the offset does not apply.
    LayoutChartBackground(*loadingBackdrop_, *loadingBackground_, {loadingCanvas_.Get()->LogicalSize()},
                          background_.ImageSize(), offset);
}
bool RhythmTestScene::PreparePresentation()
{
    if (presentationReady_)
        return true;
    if (!controller_.PrepareSession())
        return false;
    // Start both preparations before polling either. The playable screen must
    // never appear while cold hit samples are still being decoded.
    const auto audio = controller_.PrepareAudioResources(services_->audio);
    // The engine prepares one image request at a time, so the play screen's images start only after the chart BG's
    // first read has settled: the BG is first in line. A broken chart BG only warns; a broken skin image is replaced.
    const bool images = background_.Settled() && view_.PrepareAssets(*services_);
    if (!images || audio == AudioResourceState::Loading)
        return false;
    view_.Initialize(*services_, controller_.Session());
    hpGauges_.push_back(CreateSessionHpGauge(controller_.Session()));
    std::vector<std::reference_wrapper<IHpGauge>> borrowedGauges;
    for (const auto &gauge : hpGauges_) borrowedGauges.push_back(*gauge);
    controller_.SetHpGauges(borrowedGauges);
    const auto start = view_.InitialTimelineTime();
    controller_.Start(*services_, replay_ ? replay_->StartBy(start) : start);
    view_.SetProgressVisible(!replay_); // The replay's own bar stands in its place.
    view_.SetVisible(false);
    presentationReady_ = true;
    return true;
}
void RhythmTestScene::BeginScene()
{
    // A retry from the result screen stops the music the last play left playing.
    results_->StopMusic();
    view_.SetVisible(presentationReady_ && controller_.CurrentState() != PlayState::Loading);
    static_cast<void>(loadingCanvas_.SetVisible(true));
}
void RhythmTestScene::EndScene() noexcept
{
    ReleasePreparedImages();
    SaveLocalOffset();
    SavePauseChoice();
    // A slider still held when the screen is left (Esc while dragging) keeps the value shown.
    SaveBackgroundBrightness();
    view_.SetVisible(false);
    skipButton_.Hide();
    if (replay_)
        replay_->Hide();
    errorLine_.Hide();
    screenFade_.Present(0.0, 0, 0);
    static_cast<void>(loadingCanvas_.SetVisible(false));
}
// Decoded images this attempt asked for and never registered are dropped with it (risk report item 6).
void RhythmTestScene::ReleasePreparedImages() noexcept
{
    if (!services_)
        return;
    // No memory here ends the process (noexcept: std::terminate, then the crash dump).
    view_.ReleasePreparedImages(services_->visual2DRendering);
    background_.ReleasePrepared(services_->visual2DRendering);
}
void RhythmTestScene::FollowSavedVolumes()
{
    if (options_ == nullptr || options_->Values().volumes == appliedVolumes_)
        return;
    appliedVolumes_ = options_->Values().volumes;
    controller_.SetVolumes(appliedVolumes_);
}

bool RhythmTestScene::PollPresentation(const double totalSeconds)
{
    if (presentationReady_)
        return true;
    if (totalSeconds < nextPreparationPoll_)
        return false;
    if (PreparePresentation())
        return true;
    nextPreparationPoll_ = totalSeconds + 0.002;
    return false;
}

void RhythmTestScene::PresentPlay(const double deltaSeconds)
{
    const bool playing = controller_.CurrentState() == PlayState::Gameplay;
    if (playing)
        view_.AdvanceEffects(deltaSeconds);
    for (const auto &feedback : controller_.Feedback())
        view_.ApplyFeedback(feedback);
    if (playing)
        view_.UpdateInputPresentation(controller_.Keys(), deltaSeconds);
    else if (replay_) // Stopped, perhaps at a place the bar went to: the keys held there, none of them new.
        view_.UpdateInputPresentation({controller_.Keys().held, {}}, deltaSeconds);
}

void RhythmTestScene::UpdateReplay(const UpdateContext &context, SceneManager &scenes)
{
    // The recorded play takes its keys from the replay, and its controls are the replay's own: nothing in the play
    // reads the keyboard, so no key can restart it, open the menu, skip or freeze it. Only the local offset keys pass, as
    // in a play; they move the music against the chart and judge nothing.
    const InputState none;
    if (PollPresentation(context.totalSeconds))
    {
        controller_.ProcessLocalOffsetKeys(context.input);
        controller_.Update({context.deltaSeconds, context.totalSeconds, context.updateIndex, none, context.audio,
                            context.performance, context.cameToFront});
        PresentLocalOffset(context.deltaSeconds);
        PresentPlay(context.deltaSeconds);
    }
    PresentLoadingScreen();
    PresentScreenError();
    if (const auto leaving = replay_->Update(context, controller_, Window()))
        LeaveReplay(*leaving, scenes);
}

void RhythmTestScene::LeaveReplay(const ReplayStage::Leaving leaving, SceneManager &scenes)
{
    const auto next = replay_->Leave(leaving, *results_);
    results_->PutMusic(controller_.TakeContinuingMusic());
    if (!scenes.ChangeScene(std::string(next)))
        FailContract("the Scene a replay leaves to is not registered");
}

void RhythmTestScene::Update(const UpdateContext &context, SceneManager &scenes)
{
    UpdateBackground();
    FollowSavedVolumes();
    if (replay_)
    {
        UpdateReplay(context, scenes);
        return;
    }
    if (!PollPresentation(context.totalSeconds))
    {
        if (LeaveLoadingOnEscape(context, scenes))
            return;
        if (controller_.ChartError())
        {
            ShowChartError();
            return;
        }
        UpdatePauseMenu(context, scenes);
        // A Retry chosen before the play screen exists still fades out first.
        static_cast<void>(controller_.UpdatePendingRetry(context));
        UpdateLoadingSettings(context);
        PresentLoadingScreen();
        PresentScreenError();
        PresentScreenFade();
        return;
    }
    if (LeaveLoadingOnEscape(context, scenes))
        return;
    UpdateLoadingSettings(context);
    controller_.Update(context);
    UpdateSkipButton(context);
    PresentLocalOffset(context.deltaSeconds);
    PresentLoadingScreen();
    UpdatePauseMenu(context, scenes);
    PresentPlay(context.deltaSeconds);
    PresentScreenError();
    PresentScreenFade();
    if (controller_.ShouldShowResult())
        ShowResult(scenes);
}
// A chart that cannot be played has no session to pause or retry: the loading screen names why, and Esc goes back
// (LeaveLoadingOnEscape).
void RhythmTestScene::ShowChartError()
{
    loadingSettings_.Hide();
    PresentLoadingScreen();
    PresentScreenError();
}
// Esc on the loading screen (also one a Retry opened) leaves for song select at once: no pause menu, no result, no
// record. The play Scene is destroyed on exit, which stops the chart, sound and BG loads. A menu a loading failure
// opened keeps Esc, and a chosen Retry's fade takes no input.
bool RhythmTestScene::LeaveLoadingOnEscape(const UpdateContext &context, SceneManager &scenes)
{
    if (controller_.AttemptStarted() || controller_.PauseMenuOpen() || controller_.RetryPending())
        return false;
    if (!context.input.WasKeyPressed(VK_ESCAPE))
        return false;
    if (!scenes.ChangeScene(LobbySceneId))
        FailContract("the song select Scene is not registered");
    return true;
}
void RhythmTestScene::UpdateSkipButton(const UpdateContext &context)
{
    const auto window = Window();
    const bool available = controller_.SkipTarget().has_value();
    const auto pointer = skipButton_.Update(context.input, available, window.width, window.height);
    if (pointer.pressed && controller_.Skip(context))
        skipButton_.Hide();
    if (!pointer.held)
        controller_.ReleaseSkipButton();
    skipButton_.ShowHold(controller_.SkipHoldProgress());
}
void RhythmTestScene::PresentLocalOffset(const double deltaSeconds)
{
    const auto revision = controller_.LocalOffsetRevision();
    if (revision != shownOffsetRevision_ && services_)
    {
        shownOffsetRevision_ = revision;
        const auto value = controller_.LocalOffsetMs();
        const auto number = display_text::SignedInteger(value);
        offsetNotice_.Show(std::vformat(Gameplay(*texts_).localOffsetFormat, std::make_wformat_args(number)),
                           Window().width, Window().height);
        return;
    }
    offsetNotice_.Update(deltaSeconds);
}
void RhythmTestScene::UpdateLoadingSettings(const UpdateContext &context)
{
    const auto &input = context.input;
    const bool started = controller_.AttemptStarted();
    // A Retry or the restart key: a new wait, with no start key decided yet. After a played attempt it skips the idle
    // second (a quick restart stays quick); a Retry of an attempt that never started (a failed preparation) waits
    // like a first entry.
    if (controller_.Restarts() != loadingRestarts_)
    {
        loadingRestarts_ = controller_.Restarts();
        loadingWait_.Begin(!attemptWasStarted_);
    }
    attemptWasStarted_ = started;
    loadingWait_.SetPlayKeys(PlayKeys());
    // Only the loading screen (before the attempt's clock first runs) shows the plate, and not
    // under the pause menu; elsewhere the start is never held.
    const bool loading = !started && !controller_.PauseMenuOpen();
    if (!loading || !services_ || !launch_.IsValid())
    {
        if (controller_.PauseMenuOpen())
            loadingWait_.Interrupt();
        loadingSettings_.Hide();
        controller_.SetStartHeld(false);
        return;
    }
    loadingSettings_.Show(Window().width, Window().height);
    const auto interaction = loadingSettings_.Update(input);
    // The game window is active when this thread's window is the active one (another program takes it away).
    const LoadingStartWait::Frame frame{context.deltaSeconds, GetActiveWindow() != nullptr, interaction.holdStart};
    const bool held = loadingWait_.Update(input, frame);
    controller_.SetStartHeld(held && launch_.loadingStartWait);
    if (interaction.brightness)
        ApplyBackgroundBrightness(*interaction.brightness);
    if (interaction.brightnessCommitted)
        SaveBackgroundBrightness();
    // The buttons take the same step as the -/+ keys: 5 ms, Ctrl 1 ms, Shift 20 ms.
    if (interaction.offsetDirection != 0)
        static_cast<void>(controller_.AdjustLocalOffset(interaction.offsetDirection *
                                                         GameplaySessionController::LocalOffsetStepMs(input)));
    loadingSettings_.SetValues(launch_.backgroundBrightness, controller_.LocalOffsetMs());
}
// The opened chart's play keys; none before it is open.
PhysicalKeySet RhythmTestScene::PlayKeys() const
{
    PhysicalKeySet keys;
    if (!controller_.SessionReady())
        return keys;
    for (const auto &[key, action] : controller_.Session().InputMapping())
        keys.Insert(key);
    return keys;
}
void RhythmTestScene::ApplyBackgroundBrightness(const int percent)
{
    launch_.backgroundBrightness = std::clamp(percent, 0, 100);
    view_.ConfigureBackgroundBrightness(launch_.backgroundBrightness);
    if (loadingBackground_ != nullptr && background_.Image())
    {
        const float brightness = static_cast<float>(launch_.backgroundBrightness) / 100.0F;
        loadingBackground_->GetComponent<SpriteVisualComponent>()->SetTint({brightness, brightness, brightness, 1});
    }
}
namespace
{
    // Runs a save of a play's leaving path, which is noexcept. A refused save is the save's value and goes to the
    // debugger output, not to the player. Memory that runs out while the values are copied ends the process
    // (noexcept: std::terminate, then the crash dump).
    template <typename Save> void SaveQuietly(const char *const what, Save &&save) noexcept
    {
        const auto report = [what](const char *const reason) noexcept
        {
            OutputDebugStringA(what);
            OutputDebugStringA(" was not saved: ");
            OutputDebugStringA(reason);
            OutputDebugStringA("\n");
        };
        if (const std::optional<std::string> error = save())
            report(error->c_str());
    }
} // namespace
void RhythmTestScene::SaveBackgroundBrightness() noexcept
{
    if (options_ == nullptr || options_->Values().backgroundBrightness == launch_.backgroundBrightness)
        return;
    SaveQuietly("Background brightness", [this] {
        auto values = options_->Values();
        values.backgroundBrightness = launch_.backgroundBrightness;
        return options_->Save(values);
    });
}
void RhythmTestScene::SavePauseChoice() noexcept
{
    if (options_ == nullptr || !pauseMenu_.ChoiceChanged())
        return;
    SaveQuietly("Pause menu values", [this]() -> std::optional<std::string> {
        auto values = options_->Values();
        values.pauseResumeLeadInMs = static_cast<int>(pauseMenu_.Choice().leadIn.count() / 1'000);
        values.pauseRewindMeasures = static_cast<int>(pauseMenu_.Choice().measures);
        if (values.pauseResumeLeadInMs == options_->Values().pauseResumeLeadInMs &&
            values.pauseRewindMeasures == options_->Values().pauseRewindMeasures)
            return std::nullopt;
        return options_->Save(values);
    });
}
void RhythmTestScene::SaveLocalOffset() noexcept
{
    if (!controller_.LocalOffsetChanged() || !launch_.IsValid())
        return;
    SaveQuietly("Local offset", [this] {
        const LocalOffsetStore store(LocalOffsetFilePath(assets_.ExecutableDirectory()));
        return store.Set(launch_.patternPath, controller_.LocalOffsetMs());
    });
}
void RhythmTestScene::PresentScreenFade()
{
    if (services_)
        screenFade_.Present(controller_.ScreenFade(), Window().width, Window().height);
}
void RhythmTestScene::PresentLoadingScreen()
{
    const bool loading = !controller_.AttemptStarted();
    if (presentationReady_)
        view_.SetVisible(!loading);
    static_cast<void>(loadingCanvas_.SetVisible(loading));
    if (loadingCard_.Get())
        loadingCard_->SetVisible(!controller_.PauseMenuOpen());
    FillLoadingBar(loadingBarPiece_.Get(), LoadingFraction());
}
float RhythmTestScene::LoadingFraction() const
{
    if (presentationReady_)
        return 1.0F;
    // The sounds and images to prepare are known once the chart is read, so until then nothing is ready.
    if (!controller_.SessionReady())
        return 0.0F;
    FileProgress files{1, 1};
    files += background_.Progress();
    files += view_.PreparedImages();
    files += controller_.LoadedAudioFiles();
    return files.Fraction();
}
RhythmTestScene::ScreenErrorParts RhythmTestScene::CurrentScreenError() const
{
    // In GameplayErrorSource order.
    using Line = ScreenErrorParts (RhythmTestScene::*)() const;
    static constexpr std::array<Line, GameplayErrorSourceCount> lines{
        &RhythmTestScene::WarningLine, &RhythmTestScene::ChartErrorLine, &RhythmTestScene::EffectErrorLine,
        &RhythmTestScene::AudioErrorLine};
    return (this->*lines[static_cast<std::size_t>(controller_.ErrorSource())])();
}
RhythmTestScene::ScreenErrorParts RhythmTestScene::WarningLine() const
{
    const auto &text = Gameplay(*texts_);
    // Music that did not load is like no music: the attempt plays on silent and the line says why.
    if (controller_.MusicWarning())
        return {text.errorMusic, {}, *controller_.MusicWarning()};
    // The chart's BG is optional: without it the screen keeps its plain colour and says why.
    if (presentationReady_ && background_.Warning())
        return {text.errorBackground, {}, *background_.Warning(), true};
    // A skin image that did not decode was replaced; the play goes on and the line says which one.
    if (view_.SkinWarning())
        return {text.errorSkin, {}, *view_.SkinWarning()};
    return {};
}
RhythmTestScene::ScreenErrorParts RhythmTestScene::ChartErrorLine() const
{
    return {Gameplay(*texts_).errorChart, controller_.ChartError()->location, controller_.ErrorMessage()};
}
RhythmTestScene::ScreenErrorParts RhythmTestScene::EffectErrorLine() const
{
    return {Gameplay(*texts_).errorEffect, controller_.Automation().ErrorLocation(),
            controller_.Automation().ErrorCause()};
}
RhythmTestScene::ScreenErrorParts RhythmTestScene::AudioErrorLine() const
{
    return {Gameplay(*texts_).errorAudio, {}, controller_.ErrorMessage()};
}
ScreenErrorText RhythmTestScene::WidenScreenError(const ScreenErrorParts &parts) const
{
    const auto invalidText = Gameplay(*texts_).audioInitializationFailed;
    return {std::wstring(parts.kind),
            parts.chartBackground ? launch_.backgroundPath.value_or(std::filesystem::path{}).wstring()
                                  : utf8::ToWideOr(parts.location, invalidText),
            utf8::ToWideOr(parts.cause, invalidText)};
}
void RhythmTestScene::PresentScreenError()
{
    if (!services_)
        return;
    const auto parts = CurrentScreenError();
    const auto revision = texts_->Revision();
    if (!shownError_.Matches(parts, revision))
    {
        errorText_ = WidenScreenError(parts);
        shownError_ = {std::wstring(parts.kind), std::string(parts.location), std::string(parts.cause),
                       parts.chartBackground, revision};
    }
    errorLine_.Present(errorText_, Window().width, Window().height);
}
void RhythmTestScene::UpdatePauseMenu(const UpdateContext &context, SceneManager &scenes)
{
    if (!controller_.PauseMenuOpen())
    {
        pauseMenu_.Hide();
        return;
    }
    pauseMenu_.SetPreparationFailed(controller_.PreparationFailed());
    pauseMenu_.Show(Window().width, Window().height, controller_.CanContinue(),
                     controller_.Session().Timeline().MeasureSpans().size());
    if (const auto command = pauseMenu_.Update(context.input))
        std::visit([&](const auto kind) { Run(kind, context, scenes); }, *command);
}
void RhythmTestScene::Run(const GameplayPauseCommand::Resume resume, const UpdateContext &context, SceneManager &)
{
    if (controller_.ResumeFromPause(context, resume.leadIn) && !controller_.PauseMenuOpen())
        pauseMenu_.Hide();
}
void RhythmTestScene::Run(const GameplayPauseCommand::Rewind rewind, const UpdateContext &context, SceneManager &)
{
    if (controller_.RewindFromPause(context, rewind.measures) && !controller_.PauseMenuOpen())
        pauseMenu_.Hide();
}
void RhythmTestScene::Run(GameplayPauseCommand::Retry, const UpdateContext &context, SceneManager &)
{
    controller_.RetryFromPause(context);
    pauseMenu_.Hide();
}
void RhythmTestScene::Run(GameplayPauseCommand::Retire, const UpdateContext &, SceneManager &scenes)
{
    controller_.RetireFromPause();
    pauseMenu_.Hide();
    ShowResult(scenes);
}
bool RhythmTestScene::RetireForStress(const UpdateContext &context)
{
    if (!presentationReady_ || !controller_.AttemptStarted())
        return false;
    controller_.OpenPauseMenu(context);
    controller_.RetireFromPause();
    return true;
}
void RhythmTestScene::ShowResult(SceneManager &scenes)
{
    results_->PutPlayed(controller_.TakeResult());
    // A completed play's music goes on (a retired one has none).
    results_->PutMusic(controller_.TakeContinuingMusic());
    if (!scenes.ChangeScene(ResultSceneId))
        FailContract("the Result Scene is not registered");
}
void RhythmTestScene::Render(const RenderContext &)
{
    if (presentationReady_)
    {
        const auto time = controller_.Time();
        if (replay_)
            view_.UpdateHp({replay_->Hp().PercentAt(time), replay_->Hp().ClearPercent(), replay_->Hp().OffAt(time)});
        else
        {
            const auto hp = hpGauges_.front()->State();
            view_.UpdateHp({hp.percent, hp.clearPercent, controller_.HpDisabled()});
        }
        view_.UpdatePresentation(time, controller_.Automation());
    }
}
WindowResolution RhythmTestScene::Window() const noexcept
{
    return services_ ? services_->window.ClientSize() : WindowResolution{};
}
void RhythmTestScene::OnResize(std::uint32_t width, std::uint32_t height)
{
    // A larger window reads the chart BG again on the next Update; the shown image stays until then.
    background_.SetWindow({static_cast<float>(width), static_cast<float>(height)});
    view_.OnResize();
    errorLine_.OnResize(width, height);
    screenFade_.OnResize(width, height);
    offsetNotice_.OnResize(width, height);
    loadingSettings_.OnResize(width, height);
    skipButton_.OnResize(width, height);
    UpdateLoadingBackgroundLayout();
    pauseMenu_.OnResize(width, height);
    if (replay_)
        replay_->OnResize(width, height);
}
void RhythmTestScene::Shutdown() noexcept
{
    pauseMenu_.Shutdown();
    if (replay_)
        replay_->Shutdown();
    errorLine_.Shutdown();
    screenFade_.Shutdown();
    offsetNotice_.Shutdown();
    loadingSettings_.Shutdown();
    skipButton_.Shutdown();
    loadingBackdrop_.Reset();
    loadingBackground_.Reset();
    loadingCard_.Reset();
    loadingBarPiece_.Reset();
    loadingCanvas_.Reset();
    loadingImages_ = {};
    view_.Shutdown(); // Release session observers before the session.
    // Both screens that drew the chart BG are gone, so its lease ends now.
    background_.Reset();
    controller_.Shutdown();
    hpGauges_.clear();
    services_.reset();
    presentationReady_ = false;
    nextPreparationPoll_ = 0;
}

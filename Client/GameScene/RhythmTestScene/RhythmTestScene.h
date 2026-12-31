#pragma once
#include "PhantomCore.h"
#include "App/OptionSettings.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "Presentation/UiTheme.h"
#include "GameFlow/AudioDeviceHold.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "GameFlow/PlayResultSlot.h"
#include "Texts/TextCatalog.h"
#include "Mode/Results/IPlayResult.h"
#include "Presentation/UiErrorLine.h"
#include "GameFlow/GameplaySessionController.h"
#include "Submodules/GameplayLoadingSettings.h"
#include "Submodules/GameplayPauseMenu.h"
#include "Submodules/GameplayPresenter.h"
#include "Submodules/GameplayOffsetNotice.h"
#include "Presentation/Gameplay/PlayBackground.h"
#include "Submodules/GameplayScreenFade.h"
#include "Submodules/GameplaySkipButton.h"
#include "Submodules/LoadingStartWait.h"
#include "Submodules/ReplayStage.h"
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

class ChartLoadWorkers;
class OptionSettings;
class RhythmTestScene final : public PhantomCore::GameScene
{
  public:
    // launchRequest is read only here: the launch and its validated session are taken on construction.
    // workers: the game client's chart load workers (they outlive every Scene).
    explicit RhythmTestScene(GameplayLaunchStore &launchRequest,
                             PhantomCore::AudioPlaybackManager &playback,
                             ChartLoadWorkers &workers,
                             PhantomCore::ScreenVisual2DManager &screenVisuals,
                             // The game client's skin selection and theme; they outlive every Scene.
                             const SkinSetSelection &skin,
                             const UiTheme &theme,
                             // wWinMain's built-in assets: the default Songs folder and the local offset file.
                             // They outlive the game client and so every Scene.
                             const BuiltInAssets &assets,
                             bool debugMode,
                             const TextCatalog &texts,
                             // Where the finished play's result goes for the result screen: the game client's, which
                             // outlives every Scene.
                             PlayResultSlot &results,
                             // The game client's options, which outlive every Scene: the saved pause choice and
                             // volumes are read from them, and a changed background brightness or pause choice is
                             // saved to them.
                             OptionSettings &options,
                             // The game client's, told every Update whether the chart runs; null in tests.
                             AudioDeviceHold *deviceHold = nullptr);
    // Tests without options: nothing is read from or saved to them.
    RhythmTestScene(GameplayLaunchStore &launchRequest, PhantomCore::AudioPlaybackManager &playback,
                    ChartLoadWorkers &workers, PhantomCore::ScreenVisual2DManager &screenVisuals,
                    const SkinSetSelection &skin, const UiTheme &theme, const BuiltInAssets &assets, bool debugMode,
                    const TextCatalog &texts, PlayResultSlot &results);

    ~RhythmTestScene() override;

    void Initialize(const PhantomCore::EngineServices &services) override;
    void BeginScene() override;
    void EndScene() noexcept override;
    void Update(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes) override;
    void Render(const PhantomCore::RenderContext &context) override;
    void OnResize(std::uint32_t width, std::uint32_t height) override;
    void Shutdown() noexcept override;
    // The hidden stress route only (StressDriver): ends a started attempt the way Esc then Retire does, and the
    // next Update shows the result. False while the attempt has not started yet.
    bool RetireForStress(const PhantomCore::UpdateContext &context);

  private:
    // Both public constructors build the Scene here; options is null only for tests.
    RhythmTestScene(GameplayLaunchStore &launchRequest, PhantomCore::AudioPlaybackManager &playback,
                    ChartLoadWorkers &workers, PhantomCore::ScreenVisual2DManager &screenVisuals,
                    const SkinSetSelection &skin, const UiTheme &theme, const BuiltInAssets &assets, bool debugMode,
                    const TextCatalog &texts, PlayResultSlot &results, OptionSettings *options,
                    AudioDeviceHold *deviceHold);
    // Whether the chart runs now: playing, about to (its start is set on the clocks), or ended with the result yet to
    // show. Not while loading or paused.
    [[nodiscard]] bool ChartRuns() const noexcept;
    // One frame of the screen: Update, before it tells the game client whether the chart runs.
    void UpdateScreen(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes);

    // A replay's frame: the same screen without the player's keys, menu, SKIP and local offset.
    void UpdateReplay(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes);
    void LeaveReplay(ReplayStage::Leaving leaving, PhantomCore::SceneManager &scenes);
    // Prepares the session, the images and the sounds at a steady pace; true once the play screen exists.
    [[nodiscard]] bool PollPresentation(double totalSeconds);
    // Hands what the controller judged in this frame, and the keys to light, to the play screen.
    void PresentPlay(double deltaSeconds);
    void ShowResult(PhantomCore::SceneManager &scenes);
    void UpdatePauseMenu(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes);
    // What each pause menu row does.
    void Run(GameplayPauseCommand::Resume resume, const PhantomCore::UpdateContext &context,
             PhantomCore::SceneManager &);
    void Run(GameplayPauseCommand::Rewind rewind, const PhantomCore::UpdateContext &context,
             PhantomCore::SceneManager &);
    void Run(GameplayPauseCommand::Retry, const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &);
    void Run(GameplayPauseCommand::Retire, const PhantomCore::UpdateContext &, PhantomCore::SceneManager &scenes);
    bool PreparePresentation();
    // Polls the chart BG's read and puts a new image on the loading and play screens in the same frame.
    void UpdateBackground();
    void UpdateLoadingBackgroundLayout();
    // The loading screen stays until the attempt's clock first runs, also under a pause menu opened
    // before the start or after a failed preparation; its card hides while that menu is open.
    void PresentLoadingScreen();
    // Share of the attempt's files ready: the chart, then its sounds, the chart BG and the play screen's images.
    [[nodiscard]] float LoadingFraction() const;
    // A screen error before its UTF-8 parts are widened: a caption of the text catalog, then the location and
    // cause as reported, borrowed for one frame. The chart BG's location is its path instead.
    struct ScreenErrorParts
    {
        std::wstring_view kind;
        std::string_view location;
        std::string_view cause;
        bool chartBackground{};
    };
    // The parts the error line was last widened from, with the catalog revision of its captions.
    struct ShownScreenError
    {
        std::wstring kind;
        std::string location;
        std::string cause;
        bool chartBackground{};
        std::uint64_t textRevision{};

        [[nodiscard]] bool Matches(const ScreenErrorParts &parts, std::uint64_t revision) const noexcept
        {
            if (textRevision != revision || chartBackground != parts.chartBackground)
                return false;
            return kind == parts.kind && location == parts.location && cause == parts.cause;
        }
    };
    [[nodiscard]] ScreenErrorParts CurrentScreenError() const;
    // The line for each GameplayErrorSource; without an error, the first warning there is.
    [[nodiscard]] ScreenErrorParts WarningLine() const;
    [[nodiscard]] ScreenErrorParts ChartErrorLine() const;
    [[nodiscard]] ScreenErrorParts EffectErrorLine() const;
    [[nodiscard]] ScreenErrorParts AudioErrorLine() const;
    [[nodiscard]] ScreenErrorText WidenScreenError(const ScreenErrorParts &parts) const;
    void ShowChartError();
    [[nodiscard]] PhysicalKeySet PlayKeys() const;
    // Esc before the attempt starts leaves for song select; true when it did.
    bool LeaveLoadingOnEscape(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes);
    // Widens the error again only when it changed, so a shown error costs no text work per frame.
    void PresentScreenError();
    // Black over everything while a restart darkens the screen (held restart key or a chosen Retry).
    void PresentScreenFade();
    // Shows the local offset after a +/- change and keeps it for the next attempts of this pattern.
    void PresentLocalOffset(double deltaSeconds);
    // Shows SKIP while the controller allows it; a press on it skips after this frame's keys were judged.
    void UpdateSkipButton(const PhantomCore::UpdateContext &context);
    void SaveLocalOffset() noexcept;
    // The loading screen's play settings: shown until the attempt starts, they hold the start
    // while in use and apply brightness and local offset changes.
    void UpdateLoadingSettings(const PhantomCore::UpdateContext &context);
    void ApplyBackgroundBrightness(int percent);
    void SaveBackgroundBrightness() noexcept;
    // Writes a Resume/Rewind value changed in the pause menu when the play screen ends, never during play.
    void SavePauseChoice() noexcept;
    // Follows volume changes saved while playing (Alt+wheel); the attempt started with the launch request's.
    void FollowSavedVolumes();
    // The window's client size now (EngineServices::window); empty before Initialize.
    [[nodiscard]] PhantomCore::WindowResolution Window() const noexcept;
    PhantomCore::Borrowed<PlayResultSlot> results_; // The game client's (see the constructor).
    // The launch store's snapshot, taken once; declared before controller_, which starts from a copy of it.
    GameplayLaunchRequest launch_;
    // The replay this Scene plays, until the controller and replay_ have taken it over in the constructor; none for a
    // player's play.
    std::optional<ReplayLaunch> replayLaunch_;
    // The chart BG both screens show, read at the window's screen step; declared after launch_, whose path it takes.
    PlayBackground background_;
    // Lent to controller_'s session by reference. Declared before controller_ so they outlive it, and
    // Shutdown releases the session before clearing them.
    // The live play's HP, lent to controller_'s session; none while a replay plays.
    std::optional<PlayHp> hp_;
    GameplaySessionController controller_;
    GameplayPresenter view_;
    GameplayPauseMenu pauseMenu_;
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    // The game client's; it outlives this Scene (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiFonts> fonts_;         // The same.
    // style-allow(reference-member): domain type: no anchor (wWinMain's; it outlives the game client)
    const BuiltInAssets &assets_;
    AudioVolumes appliedVolumes_;
    // The loading screen's skin images; Shutdown ends them after loadingCanvas_.
    struct LoadingImages
    {
        PhantomCore::ImageLease card, barTrack, barFill;
    };
    LoadingImages loadingImages_;
    PhantomCore::ScreenCanvasHandle loadingCanvas_;
    // loadingCanvas_'s Canvas owns these; Shutdown forgets them before releasing it.
    // Black behind the chart BG, where its offset leaves the screen.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> loadingBackdrop_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> loadingBackground_; // The same.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> loadingCard_;     // The same.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> loadingBarPiece_; // The same.
    std::optional<PhantomCore::EngineServices> services_;
    UiErrorLine errorLine_;
    ShownScreenError shownError_;
    ScreenErrorText errorText_; // What errorLine_ shows, widened from shownError_.
    GameplayScreenFade screenFade_;
    GameplayOffsetNotice offsetNotice_;
    GameplayLoadingSettings loadingSettings_;
    GameplaySkipButton skipButton_;
    std::optional<ReplayStage> replay_; // Only when this Scene plays a replay.
    LoadingStartWait loadingWait_;
    std::uint32_t loadingRestarts_{}; // The controller's Restarts the start wait was last begun for.
    bool attemptWasStarted_{};        // Whether the attempt before a restart had started.
    PhantomCore::Borrowed<OptionSettings> options_; // The game client's (see the constructors); null only in tests.
    PhantomCore::Borrowed<AudioDeviceHold> deviceHold_; // The game client's (see the constructors); null only in tests.
    std::uint64_t shownOffsetRevision_{};
    bool presentationReady_{};
    double nextPreparationPoll_{};
};

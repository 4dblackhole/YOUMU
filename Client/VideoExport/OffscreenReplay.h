#pragma once

#include "App/AudioMiddleware.h"
#include "App/SkinSetSelection.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include "GameFlow/GameplaySessionController.h"
#include "GameScene/ResultScene/Submodules/IResultView.h"
#include "GameScene/RhythmTestScene/Submodules/GameplayPresenter.h"
#include "Mode/Results/IPlayResult.h"
#include "PhantomCore.h"
#include "Presentation/Gameplay/PlayBackground.h"
#include "Presentation/UiTheme.h"
#include "Records/RecordReplayCheck.h"
#include "Texts/TextCatalog.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

// A recorded play and its result screen that no window shows and no speaker plays: the play Scene's own controller,
// presenter and sounds on a clock that moves only when it is told. ReplayExport takes its pictures and its sound.
class OffscreenReplay final
{
  public:
    // The game client's parts it borrows; they outlive every Scene.
    struct Parts
    {
        ChartLoadWorkers &workers;
        const TextCatalog &texts;
        const SkinSetSelection &skin;
        const UiTheme &theme;
        // The window's screens, whose image registry the off-screen ones share.
        PhantomCore::ScreenVisual2DManager &screens;
        // The sound library the game runs on; the off-screen play is mixed by the same one.
        AudioMiddleware middleware;
    };

    // launch: what the replay plays with (its volumes, offsets and look). result: the result screen's, which outlives
    // this. services: the engine's; size: the pictures'.
    OffscreenReplay(const Parts &parts, const GameplayLaunchRequest &launch, OpenedReplay replay,
                    const IPlayResult &result, const PhantomCore::EngineServices &services,
                    PhantomCore::WindowResolution size);
    ~OffscreenReplay();
    OffscreenReplay(const OffscreenReplay &) = delete;
    OffscreenReplay &operator=(const OffscreenReplay &) = delete;

    // Loads a little more; true once the play stands at its start and the pictures can be drawn. Never waits.
    [[nodiscard]] bool Prepare();
    // Why it cannot be played (UTF-8); nothing while it can.
    [[nodiscard]] const std::optional<std::string> &Failure() const noexcept { return failure_; }

    // The result screen without its buttons. Call it before the first DrawPlay.
    [[nodiscard]] PhantomCore::VideoPicture DrawResult();
    // The play as it stands now.
    [[nodiscard]] PhantomCore::VideoPicture DrawPlay();
    // Moves the play on by one video frame and returns the stereo sound of that time, valid until the next call.
    [[nodiscard]] std::span<const float> Advance();
    // The replay has come to its end.
    [[nodiscard]] bool Ended() const noexcept { return controller_.ShouldShowResult(); }

    // The play's length in chart time and how fast it runs; valid once prepared.
    [[nodiscard]] RhythmDuration Length() const noexcept { return end_ - start_; }
    // Seconds of video after the play's end: the failure of a play that failed.
    [[nodiscard]] double SecondsAfterPlay() const noexcept
    {
        return failed_ ? GameplaySessionController::FailingDuration : 0.0;
    }
    [[nodiscard]] double Rate() const noexcept { return controller_.PlaybackRate(); }

    static constexpr int SoundRate = 48'000;

  private:
    // Keeps what the offline mixer gives out.
    class SoundRecord final : public PhantomCore::IAudioMixObserver
    {
      public:
        void OnMixed(std::span<const float> samples, std::uint32_t channels) noexcept override;
        std::vector<float> samples;
    };

    // One mixed block of sound and then the play at the new time.
    void AdvanceBlock();
    [[nodiscard]] PhantomCore::VideoPicture Draw();
    void CreateResult(const IPlayResult &result, const GameplayLaunchRequest &launch, const Parts &parts);

    PhantomCore::FixedWindowSize size_;
    PhantomCore::Borrowed<PhantomCore::IOffscreenRenderer> renderer_; // The engine's.
    SoundRecord sound_; // audio_ writes into it, so it is declared first.
    PhantomCore::AudioSystem audio_;
    PhantomCore::AudioPlaybackManager playback_;
    PhantomCore::ScreenVisual2DManager screens_;
    // The engine's drawing with the sound and the size of this play.
    PhantomCore::EngineServices services_;
    RecordedHp hp_;
    RhythmTime start_{}, end_{};
    bool failed_{}; // The recorded play failed.
    PlayBackground background_;
    GameplaySessionController controller_;
    GameplayPresenter view_;
    std::unique_ptr<IResultView> result_; // Until DrawResult.
    const PhantomCore::InputState noInput_;
    std::uint64_t blocks_{};
    bool screenMade_{};
    std::optional<std::string> failure_;
};

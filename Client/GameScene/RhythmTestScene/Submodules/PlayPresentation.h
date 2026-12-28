#pragma once
#include "GameFlow/GameplayLaunchRequest.h"
#include "GameFlow/GameplaySessionController.h"
#include "GameplayPresenter.h"
#include "Mode/Replay/ReplayPlayback.h"
#include "PhantomCore.h"
#include "Presentation/Gameplay/PlayBackground.h"

#include <memory>
#include <vector>

// The steps every play screen takes, whoever shows it: the play Scene in the window and a video export off screen.
// They hold no state; the caller owns the parts and says when.
namespace play_presentation
{
// The launch's look: the BG's place and brightness and the key beam.
void Configure(GameplayPresenter &view, const GameplayLaunchRequest &launch);

// Prepares the opened chart's sounds and then the images, a little per call; true once the attempt can begin. Both
// start before either is waited for, because the play screen must never appear while hit samples are still decoded.
[[nodiscard]] bool PrepareResources(GameplaySessionController &controller, const PlayBackground &background,
                                    GameplayPresenter &view, const PhantomCore::EngineServices &services);

// Makes the play screen. The attempt then starts with GameplaySessionController::Start. A live play lends its session
// its HP before that (CreateSessionHp); a replay's session counts none, since it shows what the attempt showed.
void CreateScreen(GameplaySessionController &controller, GameplayPresenter &view,
                  const PhantomCore::EngineServices &services);

// Hands what the controller judged in its last Update, and the keys to light, to the screen. recorded: the play is a
// replay, whose held keys stay lit while it is stopped.
void PresentStep(const GameplaySessionController &controller, GameplayPresenter &view, double deltaSeconds,
                 bool recorded);

// A replay's HP at `time`: what the attempt showed, not the session's gauge.
[[nodiscard]] GameplayHpState RecordedHpState(const RecordedHp &hp, RhythmTime time);
} // namespace play_presentation

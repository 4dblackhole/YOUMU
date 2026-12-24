#include "PlayPresentation.h"

#include "Mode/Submodules/SessionHpGauge.h"

#include <functional>

using namespace PhantomCore;

namespace play_presentation
{
void Configure(GameplayPresenter &view, const GameplayLaunchRequest &launch)
{
    view.ConfigureBackground(launch.backgroundOffsetX, launch.backgroundOffsetY);
    view.ConfigureKeyBeamOpacity(launch.keyBeamOpacity);
    view.ConfigureBackgroundBrightness(launch.backgroundBrightness);
}

bool PrepareResources(GameplaySessionController &controller, const PlayBackground &background, GameplayPresenter &view,
                      const EngineServices &services)
{
    const auto audio = controller.PrepareAudioResources(services.audio);
    // The renderer's worker reads in the order asked, so the play screen's images are asked for only after the chart
    // BG's first read has settled: the BG is first in line. A broken chart BG only warns; a broken skin image is
    // replaced.
    const bool images = background.Settled() && view.PrepareAssets();
    return images && audio != AudioResourceState::Loading;
}

void CreateScreen(GameplaySessionController &controller, GameplayPresenter &view,
                  std::vector<std::unique_ptr<IHpGauge>> &gauges, const EngineServices &services)
{
    view.Initialize(services, controller.Session());
    gauges.push_back(CreateSessionHpGauge(controller.Session()));
    std::vector<std::reference_wrapper<IHpGauge>> borrowed;
    for (const auto &gauge : gauges)
        borrowed.push_back(*gauge);
    controller.SetHpGauges(borrowed);
}

void PresentStep(const GameplaySessionController &controller, GameplayPresenter &view, const double deltaSeconds,
                 const bool recorded)
{
    const bool playing = controller.CurrentState() == PlayState::Gameplay;
    if (playing)
        view.AdvanceEffects(deltaSeconds);
    for (const auto &feedback : controller.Feedback())
        view.ApplyFeedback(feedback);
    if (playing)
        view.UpdateInputPresentation(controller.Keys(), deltaSeconds);
    else if (recorded) // Stopped, perhaps at a place the bar went to: the keys held there, none of them new.
        view.UpdateInputPresentation({controller.Keys().held, {}}, deltaSeconds);
}

GameplayHpState RecordedHpState(const RecordedHp &hp, const RhythmTime time)
{
    return {hp.PercentAt(time), hp.ClearPercent(), hp.OffAt(time)};
}
} // namespace play_presentation

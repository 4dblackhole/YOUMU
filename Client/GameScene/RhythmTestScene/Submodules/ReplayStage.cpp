#include "ReplayStage.h"
#include "GameFlow/GameplaySessionController.h"
#include "GameFlow/PlayResultSlot.h"
#include "GameFlow/YOUMUSceneIds.h"
#include <utility>

using namespace PhantomCore;

ReplayStage::ReplayStage(ReplayLaunch launch, ScreenVisual2DManager &visuals, const UiTheme &theme,
                         const TextCatalog &texts)
    : texts_(texts), controls_(visuals, theme, texts), hp_(std::move(launch.replay.script.hp)),
      marks_(std::move(launch.replay.script.controls)),
      span_{launch.replay.script.start, launch.replay.script.end}, tagKey_(std::move(launch.tagKey)),
      result_(std::move(launch.result)), record_(std::move(launch.record)), backToResult_(launch.backToResult)
{
}

std::optional<ReplayStage::Leaving> ReplayStage::Update(const UpdateContext &context,
                                                        GameplaySessionController &controller,
                                                        const WindowResolution window)
{
    if (controller.ShouldShowResult())
        return Leaving::Ended;
    if (!controller.AttemptStarted())
    {
        // The loading screen has no controls yet; Esc leaves it too, also after the sounds failed to load.
        return context.input.WasKeyPressed(VK_ESCAPE) ? std::optional{Leaving::Back} : std::nullopt;
    }
    if (!controls_.Visible())
        controls_.Show(marks_, window.width, window.height);
    const auto commands = controls_.Update(
        context.input, {controller.Time(), span_, playing_, speed_, texts_->Get(tagKey_)}, context.deltaSeconds);
    if (commands.back)
        return Leaving::Back;
    Perform(commands, context, controller);
    return std::nullopt;
}

void ReplayStage::Perform(const ReplayCommands &commands, const UpdateContext &context,
                          GameplaySessionController &controller)
{
    if (commands.speed && *commands.speed != speed_)
    {
        speed_ = *commands.speed;
        controller.SetSpeed(context, speed_);
    }
    if (commands.play && *commands.play != playing_)
    {
        playing_ = *commands.play;
        playing_ ? controller.Continue(context) : controller.Stop(context);
    }
    if (commands.seek)
        controller.MoveTo(context, *commands.seek, playing_);
}

std::string_view ReplayStage::Leave(const Leaving leaving, PlayResultSlot &results)
{
    if (leaving == Leaving::Back && !backToResult_)
        return LobbySceneId;
    results.PutRecorded(std::move(result_), std::move(record_));
    return ResultSceneId;
}

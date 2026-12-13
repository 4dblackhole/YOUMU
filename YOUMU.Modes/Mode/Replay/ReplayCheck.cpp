#include "ReplayCheck.h"
#include "Mode/Submodules/PlaySession.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include <algorithm>
#include <array>
#include <functional>
#include <tuple>

namespace
{
    // Runs each kind of step on the borrowed session. The sounds and effects of the results are not used here.
    struct StepRunner
    {
        PlaySession &session;
        void operator()(const AttemptInput &input) const
        {
            static_cast<void>(session.ProcessInput(input.key, input.edge, input.time));
        }
        void operator()(const AttemptClock &clock) const
        {
            static_cast<void>(session.UpdateHolding(clock.time, clock.heldKeys));
        }
        void operator()(const AttemptRewind &rewind) const { session.RewindJudgements(rewind.target); }
        void operator()(const AttemptRetire &retire) const { session.RetireRemaining(retire.time); }
        void operator()(const AttemptControl &control) const
        {
            session.RecordControl({control.type, control.from, control.to, 0, control.pauseMenuShown});
        }
    };

    [[nodiscard]] bool FitsLayout(const AttemptReplay &replay, const ModeInputLayout &layout)
    {
        return std::ranges::all_of(replay.inputMapping, [&layout](const auto &mapped)
                                   {
                                       return std::ranges::find(layout.bindings, mapped.second,
                                                                &ModeInputBinding::action) != layout.bindings.end();
                                   });
    }

    // What a record keeps in columns beside the detail and a replay decides.
    [[nodiscard]] auto JudgedColumns(const PlayResultSummary &summary)
    {
        return std::tuple{summary.accuracy.Units(), summary.score,        summary.totalNotes,
                          summary.processedNotes,   summary.maximumCombo, summary.pauseMenuUsed,
                          summary.IsCleared()};
    }
} // namespace

void RunAttemptStep(PlaySession &session, const AttemptStep &step)
{
    std::visit(StepRunner{session}, step);
}

std::variant<std::unique_ptr<IPlayResult>, ReplayProblem> RunReplay(PlaySession &session, const AttemptReplay &replay,
                                                                    const PlayResultSummary &recorded)
{
    if (!FitsLayout(replay, session.InputLayout()))
        return ReplayProblem::Damaged;
    session.SetInputMapping(replay.inputMapping);
    const auto gauge = CreateSessionHpGauge(session);
    session.SetHpGauges(std::array{std::ref(*gauge)});
    session.SetResultInitialTime(recorded.initialTime);
    for (const auto &step : replay.log.Steps())
        RunAttemptStep(session, step);
    auto result = session.TakeResult(recorded.endReason, recorded.endTime, replay.localOffsetChange);
    session.SetHpGauges({}); // The session must not keep the gauge that ends here.
    return result;
}

std::optional<ReplayProblem> CheckReplay(PlaySession &session, const AttemptReplay &replay,
                                         const IPlayResult &recorded)
{
    const auto run = RunReplay(session, replay, recorded.Summary());
    if (const auto *problem = std::get_if<ReplayProblem>(&run))
        return *problem;
    const auto &played = *std::get<std::unique_ptr<IPlayResult>>(run);
    const bool same = JudgedColumns(played.Summary()) == JudgedColumns(recorded.Summary()) &&
                      played.SaveDetail() == recorded.SaveDetail();
    return same ? std::nullopt : std::optional{ReplayProblem::ResultDiffers};
}

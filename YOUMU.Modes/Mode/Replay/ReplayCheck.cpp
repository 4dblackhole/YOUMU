#include "ReplayCheck.h"
#include "Mode/Submodules/PlaySession.h"
#include "Mode/Submodules/SessionHpGauge.h"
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
        void operator()(const AttemptPause &pause) const { session.RecordPause(pause.time, pause.menuShown); }
        void operator()(const AttemptResume &resume) const { session.RecordResume(resume.from, resume.to); }
        void operator()(const AttemptSkip &skip) const { session.RecordSkip(skip.from, skip.to); }
        void operator()(const AttemptRewind &rewind) const { session.Rewind(rewind.from, rewind.to); }
        void operator()(const AttemptRetire &retire) const { session.RetireRemaining(retire.time); }
    };

    // The mode's layout with the replay's keys, or nothing when its columns are not the mode's or hold more slots.
    [[nodiscard]] std::optional<ModeInputLayout> LayoutOf(const AttemptReplay &replay, ModeInputLayout layout)
    {
        if (replay.keys.size() != layout.bindings.size())
            return std::nullopt;
        for (auto &binding : layout.bindings)
        {
            const auto recorded = replay.keys.find(binding.id);
            const auto slots = binding.keys.size();
            if (recorded == replay.keys.end() || recorded->second.size() > slots)
                return std::nullopt;
            binding.keys = recorded->second;
            binding.keys.resize(slots, 0);
        }
        return layout;
    }

    // What a record keeps in columns beside the detail and a replay decides.
    [[nodiscard]] auto JudgedColumns(const PlayResultSummary &summary)
    {
        return std::tuple{summary.accuracy.Units(), summary.score,        summary.totalNotes,
                          summary.processedNotes,   summary.maximumCombo, summary.pauseMenuUsed,
                          summary.IsCleared()};
    }

    // Plays the whole replay (see RunReplay); nothing when its keys do not fit the session's mode.
    [[nodiscard]] std::optional<ReplayRun> RunWhole(PlaySession &session, const AttemptReplay &replay,
                                                    const PlayResultSummary &recorded)
    {
        if (!UseReplayKeys(session, replay))
            return std::nullopt;
        const auto gauge = CreateSessionHpGauge(session);
        session.SetHpGauges(std::array{std::ref(*gauge)});
        session.SetResultInitialTime(recorded.initialTime);
        for (const auto &step : replay.log.Steps())
            RunAttemptStep(session, step);
        ReplayRun run;
        run.steps = session.JudgedSteps();
        run.result = session.TakeResult(recorded.endReason, recorded.endTime, replay.localOffsetChange);
        session.SetHpGauges({}); // The session must not keep the gauge that ends here.
        return run;
    }
} // namespace

void RunAttemptStep(PlaySession &session, const AttemptStep &step)
{
    std::visit(StepRunner{session}, step);
}

bool UseReplayKeys(PlaySession &session, const AttemptReplay &replay)
{
    auto layout = LayoutOf(replay, session.InputLayout());
    if (!layout)
        return false;
    auto mapping = InputMappingOf(*layout);
    session.SetInputLayout(std::move(*layout));
    session.SetInputMapping(std::move(mapping));
    return true;
}

std::variant<std::unique_ptr<IPlayResult>, ReplayProblem> RunReplay(PlaySession &session, const AttemptReplay &replay,
                                                                    const PlayResultSummary &recorded)
{
    auto run = RunWhole(session, replay, recorded);
    if (!run)
        return ReplayProblem::Damaged;
    return std::move(run->result);
}

std::variant<ReplayRun, ReplayProblem> RunCheckedReplay(PlaySession &session, const AttemptReplay &replay,
                                                        const IPlayResult &recorded)
{
    auto run = RunWhole(session, replay, recorded.Summary());
    if (!run)
        return ReplayProblem::Damaged;
    const auto &played = *run->result;
    const bool same = JudgedColumns(played.Summary()) == JudgedColumns(recorded.Summary()) &&
                      played.SaveDetail() == recorded.SaveDetail();
    if (!same)
        return ReplayProblem::ResultDiffers;
    return std::move(*run);
}

std::optional<ReplayProblem> CheckReplay(PlaySession &session, const AttemptReplay &replay,
                                         const IPlayResult &recorded)
{
    const auto run = RunCheckedReplay(session, replay, recorded);
    const auto *problem = std::get_if<ReplayProblem>(&run);
    return problem ? std::optional{*problem} : std::nullopt;
}

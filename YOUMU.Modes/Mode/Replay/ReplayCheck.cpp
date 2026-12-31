#include "ReplayCheck.h"
#include "Mode/Submodules/PlaySession.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include <tuple>

namespace
{
    // Runs each kind of step on the borrowed session. The sounds and effects of the results are not used here.
    struct StepRunner
    {
        PlaySession &session; // style-allow(reference-member): one call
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

std::variant<ReplayRun, ReplayProblem> RunReplay(PlaySession &session, const AttemptReplay &replay,
                                                 const PlayResultSummary &recorded)
{
    if (!UseReplayKeys(session, replay))
        return ReplayProblem::Damaged;
    PlayHp hp = CreateSessionHp(session);
    session.SetHp(&hp);
    // The gauge of a record played before today's gauges is not counted any more: its result keeps the HP it had.
    if (session.Options().hpGauge == HpGaugeKind::Legacy)
        session.KeepRecordedHp({recorded.hpGauges, recorded.judgedHpGauge, recorded.hpHistory});
    session.SetResultInitialTime(recorded.initialTime);
    for (const auto &step : replay.log.Steps())
        RunAttemptStep(session, step);
    ReplayRun run;
    run.steps = session.JudgedSteps();
    run.result = session.TakeResult(recorded.endReason, recorded.endTime, replay.localOffsetChange);
    run.hpShown.assign(hp.ShownHistory().begin(), hp.ShownHistory().end());
    run.hpRanOutAt = session.HpRanOutAt();
    session.SetHp(nullptr); // The session must not keep the HP that ends here.
    return run;
}

std::variant<ReplayRun, ReplayProblem> RunCheckedReplay(PlaySession &session, const AttemptReplay &replay,
                                                        const IPlayResult &recorded)
{
    auto run = RunReplay(session, replay, recorded.Summary());
    const auto *whole = std::get_if<ReplayRun>(&run);
    if (whole == nullptr)
        return run;
    const auto &played = *whole->result;
    const bool same = JudgedColumns(played.Summary()) == JudgedColumns(recorded.Summary()) &&
                      played.SaveDetail() == recorded.SaveDetail();
    if (!same)
        return ReplayProblem::ResultDiffers;
    // An attempt its gauge ended stopped at that step: the log's last step is the one HP ran out at when judged again.
    const auto steps = replay.log.Steps();
    if (whole->hpRanOutAt && (steps.empty() || StepTime(steps.back()) != *whole->hpRanOutAt))
        return ReplayProblem::ResultDiffers;
    return run;
}

std::optional<ReplayProblem> CheckReplay(PlaySession &session, const AttemptReplay &replay,
                                         const IPlayResult &recorded)
{
    const auto run = RunCheckedReplay(session, replay, recorded);
    const auto *problem = std::get_if<ReplayProblem>(&run);
    return problem ? std::optional{*problem} : std::nullopt;
}

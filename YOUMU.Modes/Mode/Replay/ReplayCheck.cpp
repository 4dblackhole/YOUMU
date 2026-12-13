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
} // namespace

void RunAttemptStep(PlaySession &session, const AttemptStep &step)
{
    std::visit(StepRunner{session}, step);
}

std::variant<std::unique_ptr<IPlayResult>, ReplayProblem> RunReplay(PlaySession &session, const AttemptReplay &replay,
                                                                    const PlayResultSummary &recorded)
{
    auto layout = LayoutOf(replay, session.InputLayout());
    if (!layout)
        return ReplayProblem::Damaged;
    auto mapping = InputMappingOf(*layout);
    session.SetInputLayout(std::move(*layout));
    session.SetInputMapping(std::move(mapping));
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

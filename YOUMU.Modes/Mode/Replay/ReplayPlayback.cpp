#include "ReplayPlayback.h"
#include "Mode/Submodules/PlaySession.h"
#include <algorithm>
#include <iterator>
#include <utility>

namespace
{
    // Steps with the latest time reached so far, so playing never goes back.
    [[nodiscard]] std::vector<ReplayStep> InPlayOrder(std::vector<AttemptJudgedStep> judged)
    {
        std::vector<ReplayStep> steps;
        steps.reserve(judged.size());
        RhythmTime reached = RhythmTime::min();
        for (auto &step : judged)
        {
            reached = std::max(reached, StepTime(step.step));
            steps.push_back({reached, std::move(step)});
        }
        return steps;
    }

    [[nodiscard]] bool TurnsHpOff(const PlayControlEvent &control) noexcept
    {
        return control.pauseMenuShown || control.type == PlayControlType::Rewind;
    }

    // Judges the step again; one that plays late (see ReplayStep) is silent.
    [[nodiscard]] NoteProcessResult Judge(PlaySession &session, const ReplayStep &step)
    {
        auto result = session.Repeat(step.judged);
        if (StepTime(step.judged.step) < step.playsAt)
            result.audioCues.clear();
        return result;
    }
} // namespace

RecordedHp::RecordedHp(const PlayResultSummary &summary, std::vector<HpShownPoint> shown) : curve_(std::move(shown))
{
    if (curve_.empty())
    {
        const auto add = [this](const RhythmTime time, const double percent)
        { curve_.push_back({time, {{.kind = HpGaugeKind::Legacy, .percent = percent}, std::nullopt}}); };
        add(RhythmTime::min(), HpStartPercentOf(HpGaugeKind::Legacy));
        if (summary.hpHistory)
            for (const HpHistoryPoint &point : *summary.hpHistory)
                add(point.time, point.percent);
    }
    // A local offset change moves the clock back, and a point may then be earlier than the one before it.
    for (std::size_t i = 1; i < curve_.size(); ++i)
        curve_[i].time = std::max(curve_[i].time, curve_[i - 1].time);
    const auto off = std::ranges::find_if(summary.controls, TurnsHpOff);
    if (off != summary.controls.end())
        offFrom_ = off->from;
}

HpShown RecordedHp::At(const RhythmTime time) const noexcept
{
    const auto next = std::ranges::upper_bound(curve_, time, {}, &HpShownPoint::time);
    return next == curve_.begin() ? HpShown{} : std::prev(next)->shown;
}

ReplayScript MakeReplayScript(const PlayResultSummary &played, ReplayRun run)
{
    ReplayScript script;
    script.steps = InPlayOrder(std::move(run.steps));
    script.hp = RecordedHp(played, std::move(run.hpShown));
    script.controls = played.controls;
    script.start = played.initialTime;
    // Retire after a Resume ends the attempt before the latest time it reached.
    script.end = script.steps.empty() ? played.endTime : std::max(played.endTime, script.steps.back().playsAt);
    script.endReason = played.endReason;
    script.failed = played.IsFailed();
    script.recordedOffset = played.globalOffset;
    return script;
}

std::vector<AudioCueRequest> CollectCues(PlaySession &session, const std::span<const ReplayStep> steps)
{
    std::vector<AudioCueRequest> cues;
    for (const ReplayStep &step : steps)
        std::ranges::move(Judge(session, step).audioCues, std::back_inserter(cues));
    session.Reset();
    // Stable: two hands at one time keep the order they were judged in.
    std::ranges::stable_sort(cues, {}, &AudioCueRequest::timelineTime);
    return cues;
}

std::variant<ReplayScript, ReplayProblem> OpenReplay(PlaySession &session, const AttemptReplay &replay,
                                                     const IPlayResult &recorded)
{
    auto run = RunCheckedReplay(session, replay, recorded);
    if (const auto *problem = std::get_if<ReplayProblem>(&run))
        return *problem;
    auto &played = std::get<ReplayRun>(run);
    // Read before the run moves: the summary is the result's, which the script does not keep.
    const std::unique_ptr<IPlayResult> result = std::move(played.result);
    return MakeReplayScript(result->Summary(), std::move(played));
}

std::optional<ReplayPlayback::Played> ReplayPlayback::Next(PlaySession &session, const RhythmTime time)
{
    if (next_ == steps_.size() || steps_[next_].playsAt > time)
        return std::nullopt;
    return Run(session, steps_[next_++]);
}

void ReplayPlayback::MoveTo(PlaySession &session, const RhythmTime time)
{
    const bool back = next_ > 0 && steps_[next_ - 1].playsAt > time;
    if (back)
    {
        session.Reset();
        next_ = 0;
        held_.Clear();
    }
    while (Next(session, time))
    {
    }
}

ReplayPlayback::Played ReplayPlayback::Run(PlaySession &session, const ReplayStep &step)
{
    const auto &attempt = step.judged.step;
    const auto *input = std::get_if<AttemptInput>(&attempt);
    Played played;
    if (input == nullptr)
        held_ = std::get<AttemptClock>(attempt).heldKeys;
    else if (input->edge == InputEdge::Released)
        held_.Erase(input->key);
    else
    {
        held_.Insert(input->key);
        played.pressedKey = input->key;
    }
    played.result = Judge(session, step);
    return played;
}

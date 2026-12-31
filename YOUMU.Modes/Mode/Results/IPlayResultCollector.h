#pragma once
#include "Mode/Results/IPlayResult.h"
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

struct PlayStatistics
{
    std::size_t combo{};
    std::size_t maximumCombo{};
    // Same ordering as JudgementGrade: MAX, PERFECT, GREAT, GOOD, BAD, MISS.
    std::array<std::size_t, 6> judgements{};
    std::size_t okCount{};
    std::size_t poorCount{};
    // Signed timing errors of every graded hit (the result's timing samples): their sum and count give the live
    // mean error. A big note's two hits are two samples but one judgement count.
    RhythmDuration timingErrorSum{};
    std::size_t timingErrorCount{};
};

// What the session knows of a finished attempt; the collector adds it to its own judgement data.
struct PlayOutcome
{
    PlayEndReason endReason{PlayEndReason::Interrupted};
    RhythmTime endTime{};
    std::uint32_t score{};
    std::vector<PlayControlEvent> controls;
    std::vector<HpGaugeState> hpGauges;
    HpGaugeKind judgedHpGauge{HpGaugeKind::Legacy};
    std::optional<std::vector<HpHistoryPoint>> hpHistory;
    std::optional<AttemptReplay> replay;
    std::optional<std::string> chartVersion;

    // Moves the outcome into a result's summary.
    void MoveInto(PlayResultSummary &summary) &&
    {
        summary.endReason = endReason;
        summary.endTime = endTime;
        summary.score = score;
        summary.controls = std::move(controls);
        summary.pauseMenuUsed = std::ranges::any_of(summary.controls, &PlayControlEvent::pauseMenuShown);
        summary.hpGauges = std::move(hpGauges);
        summary.judgedHpGauge = judgedHpGauge;
        summary.hpHistory = std::move(hpHistory);
        summary.replay = std::move(replay);
        summary.chartVersion = std::move(chartVersion);
    }
};

class IPlayResultCollector
{
  public:
    virtual ~IPlayResultCollector() = default;
    virtual void Consume(const NoteProcessResult &result, bool keyPressed) = 0;
    virtual void RecordRetirement(const NoteAccuracy &accuracy) = 0;
    virtual void SetInitialTime(RhythmTime time) noexcept = 0;
    virtual void Reset() noexcept = 0;
    // Rewind replaces the judgement data; the session judges the steps before its target again.
    virtual void ResetJudgements() noexcept = 0;
    virtual PlayStatistics Statistics() const noexcept = 0;
    virtual std::unique_ptr<IPlayResult> TakeResult(PlayOutcome outcome) = 0;
};

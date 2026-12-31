#pragma once

#include "Judgement/AccuracyScore.h"
#include "Judgement/JudgeLevel.h"
#include "Gauge/IHpGauge.h"
#include <algorithm>
#include "Mode/PlayOptions.h"
#include "Mode/Replay/AttemptLog.h"
#include "Mode/Results/PlayControlEvent.h"
#include "Note/Submodules/NoteTypes.h"
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

enum class PlayEndReason
{
    Completed,
    Interrupted
};

struct PlayResultSummary
{
    std::filesystem::path patternPath;
    std::string patternName;
    AccuracyScore accuracy;
    std::uint32_t score{};
    std::size_t totalNotes{};
    std::size_t processedNotes{};
    std::size_t unprocessedNotes{};
    std::size_t maximumCombo{};
    PlayEndReason endReason{PlayEndReason::Interrupted};
    RhythmTime initialTime{};
    RhythmTime endTime{};
    JudgeLevel judgementLevel;
    PlayOptions playOptions;
    std::vector<PlayControlEvent> controls;
    RhythmDuration globalOffset{}; // The compiled offset, local offset included; a replay compiles the chart with it.
    // The whole attempt, undone parts included. None for a result read back from a record and for an attempt that
    // cannot be played again.
    std::optional<AttemptReplay> replay;
    // The chart version (ChartVersionOf) of the files played; the record and its replay belong to it. None when the
    // session was not made from files.
    std::optional<std::string> chartVersion;
    bool pauseMenuUsed{};
    // The gauges the play counted, the highest first: one, Floating's four, or the one a record played before today's
    // gauges kept (HpGaugeKind::Legacy).
    std::vector<HpGaugeState> hpGauges;
    // The one of them that decided the result, as the play's gauge set chose it when the result was taken (PlayHp).
    HpGaugeKind judgedHpGauge{HpGaugeKind::Legacy};
    // The curve of the gauge that decides the result (JudgedHp).
    std::optional<std::vector<HpHistoryPoint>> hpHistory;
    // The gauge that decided the result; null when the play counted none.
    [[nodiscard]] const HpGaugeState *JudgedHp() const noexcept
    {
        const auto judged = std::ranges::find(hpGauges, judgedHpGauge, &HpGaugeState::kind);
        return judged == hpGauges.end() ? nullptr : &*judged;
    }
    bool CanUseHp() const noexcept
    {
        return !pauseMenuUsed && totalNotes != 0 &&
            !std::ranges::any_of(controls, [](const auto &control) { return control.type == PlayControlType::Rewind; });
    }
    // The play ended where its chosen gauge did (HP-01.11), not at the chart's end: it is completed, HP counted, and
    // the gauge that decides it is one that ends when empty and is empty. Floating never ends a play this way.
    [[nodiscard]] bool EndedByHp() const noexcept
    {
        const HpGaugeState *const judged = JudgedHp();
        const bool ranOut = judged != nullptr && judged->applicable && !judged->passed;
        if (endReason != PlayEndReason::Completed || !CanUseHp() || !ranOut)
            return false;
        return HpEndsWhenEmpty(judged->kind);
    }
    bool IsCleared() const noexcept
    {
        const HpGaugeState *const judged = JudgedHp();
        const bool passed = judged != nullptr && judged->applicable && judged->passed;
        return endReason == PlayEndReason::Completed && CanUseHp() && passed;
    }
    // The play failed (FAIL-01): it went to its end, or to where its gauge ended, with HP counting, and the gauge that
    // decides it did not pass. A play left early (Retire) and one whose HP was turned off are neither cleared nor failed.
    [[nodiscard]] bool IsFailed() const noexcept
    {
        const HpGaugeState *const judged = JudgedHp();
        const bool notPassed = judged != nullptr && judged->applicable && !judged->passed;
        return endReason == PlayEndReason::Completed && CanUseHp() && notPassed;
    }
};

// One judgement and how many times the play got it. key is the judgement's Judgements.* text key.
struct JudgementCount
{
    std::string_view key;
    std::size_t count{};
};

class IPlayResult
{
  public:
    virtual ~IPlayResult() = default;
    virtual std::string_view ModeId() const noexcept = 0;
    virtual const PlayResultSummary &Summary() const noexcept = 0;
    // The play's judgement counts in the order the mode shows them (result screen, record tooltip).
    // The mode owns this list, so screens that show results never need the concrete result type.
    // Empty when the mode has no judgement counts to show.
    virtual std::vector<JudgementCount> JudgementCounts() const = 0;
    // The detail a local record keeps with its summary so the result screen can be shown again; the mode's
    // LoadResult reads it back. Empty when the mode keeps no saved format.
    [[nodiscard]] virtual std::string SaveDetail() const = 0;
};

// A recorded result rebuilt from its saved detail (IPlayResult::SaveDetail), or why it could not be: a damaged detail,
// one of an unknown version, a mode that keeps none. Like ModeLoadResult, it has a result exactly when it succeeded.
struct PlayResultLoad
{
    std::unique_ptr<IPlayResult> result;
    std::string problem; // Empty when it succeeded, and when there was no detail to read.

    [[nodiscard]] bool Succeeded() const noexcept { return result != nullptr; }
};

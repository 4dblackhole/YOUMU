#pragma once
#include "Mode/Replay/ReplayCheck.h"
#include <cstddef>
#include <optional>
#include <span>
#include <variant>
#include <vector>

// HP while a replay plays: what the attempt showed, not judged again as it plays. HP stopped at the first pause menu or
// Rewind and counted what a Rewind undid later, which the steps that still count cannot give.
class RecordedHp final
{
  public:
    RecordedHp() = default;
    // shown: what the whole attempt showed when it was judged again (ReplayRun::hpShown). Empty for an attempt whose
    // gauge is not counted any more (HpGaugeKind::Legacy): it shows the curve its record kept.
    RecordedHp(const PlayResultSummary &summary, std::vector<HpShownPoint> shown);
    // The gauge on screen at `time` and its percent.
    [[nodiscard]] HpShownPoint At(RhythmTime time) const noexcept;
    // Whether the attempt had turned HP off by then.
    [[nodiscard]] bool OffAt(RhythmTime time) const noexcept { return offFrom_ && time >= *offFrom_; }

  private:
    std::vector<HpShownPoint> curve_; // In time order, from where the gauge started.
    std::optional<RhythmTime> offFrom_;
};

// One step with the time it plays at. Resume moved the clock back over judged notes, so a step may be earlier than one
// before it; it then plays together with that one, and every time has exactly one state.
struct ReplayStep
{
    RhythmTime playsAt{};
    AttemptJudgedStep judged;
};

// A checked replay ready to play: what Rewind undid is left out, only its marks are in `controls`.
struct ReplayScript
{
    std::vector<ReplayStep> steps; // playsAt never decreases.
    RecordedHp hp;
    std::vector<PlayControlEvent> controls;
    RhythmTime start{}, end{};
    PlayEndReason endReason{PlayEndReason::Completed};
    // The recorded play failed (PlayResultSummary::IsFailed). The playback counts no HP, so the record says it.
    bool failed{};
    // The offset the chart was compiled with: the record's (PlayResultSummary::globalOffset). The steps run at the times
    // it gave; the player's offsets of today line the music up instead (ReplayMusicLead).
    RhythmDuration recordedOffset{};
    // Every sound the steps make, in time order (CollectCues), so each can be scheduled before its step runs. The names
    // are the ones of the session the script plays on, which outlives them.
    std::vector<AudioCueRequest> cues;
};

// The script of a replay that was played to its end: the run's result and the steps it gave.
[[nodiscard]] ReplayScript MakeReplayScript(const PlayResultSummary &played, ReplayRun run);

// The sounds `steps` make on `session`, a new one with the replay's keys, in the order of their times (each cue's
// timelineTime: a held note's tick sounds at the tick, not at the clock step that judged it). A step that plays late
// (see ReplayStep) makes none. The session runs every step once and then starts over.
[[nodiscard]] std::vector<AudioCueRequest> CollectCues(PlaySession &session, std::span<const ReplayStep> steps);

// Plays `replay` once from start to end on `session`, a new one of the same chart and options, and makes its script
// when that gives exactly `recorded` (RunCheckedReplay). The session has ended with it: the script plays on another new
// one, with the replay's keys (UseReplayKeys).
[[nodiscard]] std::variant<ReplayScript, ReplayProblem> OpenReplay(PlaySession &session, const AttemptReplay &replay,
                                                                   const IPlayResult &recorded);

// Where a replay stands in its script. It runs the script's steps and nothing else on the session, which has judged
// nothing but them: one more clock step could judge a note before its recorded input. It knows no clock, sound or
// screen.
class ReplayPlayback final
{
  public:
    struct Played
    {
        NoteProcessResult result;
        std::optional<PhysicalKey> pressedKey;
    };

    explicit ReplayPlayback(std::vector<ReplayStep> steps) noexcept : steps_(std::move(steps)) {}
    // Runs the next step that plays at or before `time`; nothing when there is none. A step that plays late (see
    // ReplayStep) makes no sound.
    [[nodiscard]] std::optional<Played> Next(PlaySession &session, RhythmTime time);
    // Puts the session in the state it had at `time`, every step at that time included, whichever way that is.
    void MoveTo(PlaySession &session, RhythmTime time);
    [[nodiscard]] const PhysicalKeySet &HeldKeys() const noexcept { return held_; }

  private:
    Played Run(PlaySession &session, const ReplayStep &step);

    std::vector<ReplayStep> steps_;
    std::size_t next_{};
    PhysicalKeySet held_;
};

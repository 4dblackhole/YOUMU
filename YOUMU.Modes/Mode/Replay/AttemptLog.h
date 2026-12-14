#pragma once
#include "Common/RhythmTypes.h"
#include "Mode/ModeInputLayout.h"
#include "Mode/Results/PlayControlEvent.h"
#include "Note/Submodules/NoteTypes.h"
#include <cstddef>
#include <optional>
#include <span>
#include <variant>
#include <vector>

// The steps of an attempt: each one is a call that reached its PlaySession, so running them in order on a new
// session of the same chart judges the same play again (RunAttemptStep).

// One key edge passed to ProcessInput. The key's column and action come from the attempt's keys (AttemptReplay).
struct AttemptInput
{
    RhythmTime time{};
    PhysicalKey key{};
    InputEdge edge{InputEdge::Pressed};
};
// One Update that changed something: it judged or finished a note, or the held keys differed from what the steps
// before it left (a key pressed or released while no input was judged, such as during Loading or Pause).
struct AttemptClock
{
    RhythmTime time{};
    PhysicalKeySet heldKeys;
};
// The steps below are the attempt's controls. Each is both the marker a result or a replay shows and what it did to the
// judgements, so the two cannot disagree. A pause, a resume and a skip judge nothing; a shown menu turns HP off.
struct AttemptPause
{
    RhythmTime time{};
    bool menuShown{};
};
struct AttemptResume
{
    RhythmTime from{}, to{};
};
struct AttemptSkip
{
    RhythmTime from{}, to{};
};
// The judgements at or after `to` were undone and HP went off.
struct AttemptRewind
{
    RhythmTime from{}, to{};
};
// Every unfinished note became a MISS.
struct AttemptRetire
{
    RhythmTime time{};
};
using AttemptStep = std::variant<AttemptInput, AttemptClock, AttemptPause, AttemptResume, AttemptSkip, AttemptRewind,
                                 AttemptRetire>;
// When the step happened on the chart clock: where it started from when it moved the clock.
[[nodiscard]] RhythmTime StepTime(const AttemptStep &step) noexcept;

// An input or clock step that the attempt's judgements still come from: Rewind takes out the ones it undoes.
struct AttemptJudgedStep
{
    AttemptStep step;
    // Whether the input's action was held after it. The steps a Rewind removed may have pressed another key of the
    // action, so judging the input again cannot work it out.
    bool actionHeldAfter{};
};

// Everything that decided the outcome of one attempt, in the order it happened. Times are not sorted: Resume and
// Rewind move the clock back. Who made the steps (a player's keys or anything else) is not part of it.
class AttemptLog final
{
  public:
    // Returns the step's index.
    std::size_t Add(AttemptStep step);
    void Reserve(std::size_t steps) { steps_.reserve(steps); }
    void Clear() noexcept { steps_.clear(); }
    [[nodiscard]] std::span<const AttemptStep> Steps() const noexcept { return steps_; }
    // The key edges alone, in order; equal times keep their order.
    [[nodiscard]] std::vector<AttemptInput> Inputs() const;
    // The control steps as the result keeps them, each with the number of inputs before it.
    [[nodiscard]] std::vector<PlayControlEvent> Controls() const;

  private:
    std::vector<AttemptStep> steps_;
};

// What a finished attempt leaves for playing it again, beside the options, offsets and end its result keeps.
struct AttemptReplay
{
    AttemptLog log;
    // The keys that played, by the mode's column (ModeInputBinding::id) and in slot order, as Max strokes left them; 0
    // is an unassigned slot. The player's key settings may change later, and the action alone would not say which
    // column (left or right) a key belonged to.
    InputKeyOverrides keys;
    // How far the local offset moved after the chart was compiled; the music is that much ahead of chart time.
    RhythmDuration localOffsetChange{};
};

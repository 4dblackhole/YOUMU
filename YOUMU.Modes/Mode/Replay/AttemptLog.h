#pragma once
#include "Common/RhythmTypes.h"
#include "Mode/Results/PlayControlEvent.h"
#include "Note/Submodules/NoteTypes.h"
#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <variant>
#include <vector>

// The steps of an attempt: each one is a call that reached its PlaySession, so running them in order on a new
// session of the same chart judges the same play again (RunAttemptStep).

// One key edge passed to ProcessInput. The key's action comes from the attempt's input mapping.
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
// RewindJudgements: the judgements at or after target were undone.
struct AttemptRewind
{
    RhythmTime target{};
};
// RetireRemaining: every unfinished note became a MISS.
struct AttemptRetire
{
    RhythmTime time{};
};
// A pause menu or transport action. It marks where the clock was and went; what it did to the judgements is in the
// steps around it.
struct AttemptControl
{
    PlayControlType type{};
    RhythmTime from{}, to{};
    bool pauseMenuShown{};
};
using AttemptStep = std::variant<AttemptInput, AttemptClock, AttemptRewind, AttemptRetire, AttemptControl>;
// When the step happened on the chart clock; a control's starting time, a rewind's target.
[[nodiscard]] RhythmTime StepTime(const AttemptStep &step) noexcept;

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
    std::map<PhysicalKey, NoteAction> inputMapping;
    // How far the local offset moved after the chart was compiled; the music is that much ahead of chart time.
    RhythmDuration localOffsetChange{};
};

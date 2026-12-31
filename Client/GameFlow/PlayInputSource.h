#pragma once
#include "Common/RhythmTypes.h"
#include "Mode/Results/IPlayResult.h"
#include "Note/Submodules/NoteTypes.h"
#include "PhantomCore.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

class PlaySession;
class RhythmTimer;

// The play keys the screen lights. They are key values, not columns: the session's InputLayout gives each key its
// column and slot, and only a column's first key adds the press flash.
struct PlayKeyState
{
    PhysicalKeySet held;
    PhysicalKeySet pressed; // In this frame.
};

// A part of one play frame that is judged without a control key in it. Borrowed for the call.
struct PlayStretch
{
    const PhantomCore::InputState &input; // style-allow(reference-member): one call
    // The frame's input events [firstEvent, endEvent) belong to this part.
    std::size_t firstEvent{};
    std::size_t endEvent{};
    const RhythmTimer &timer; // style-allow(reference-member): one call
    // Events before this QPC time, while the clock did not run, are not judged.
    std::int64_t startTicks{};
    // Where the clock stands at the end of the part, with the keys held just before endEvent.
    RhythmTime until{};
};

// Takes the result of each step in the order the session ran them, so its sounds start before the next step. Sounds
// known beforehand (IPlayInputSource::KnownCues) are not among them.
class IPlayStepReceiver
{
  public:
    virtual void Receive(NoteProcessResult result, bool keyPressed) = 0;

  protected:
    ~IPlayStepReceiver() = default;
};

// When a play that knows its end is over, and how it ended.
struct PlayEnd
{
    RhythmTime time{};
    PlayEndReason reason{PlayEndReason::Completed};
    // The recorded play failed (ReplayScript::failed).
    bool failed{};
};

// Where a play's input comes from. The source makes every call that judges a running play (PlaySession::ProcessInput
// and UpdateHolding), the clock's included: a recorded play runs its own clock steps, and one more update would judge
// notes before their recorded input. The controls (ESC, SKIP, restart, the Debug freeze) are the controller's.
class IPlayInputSource
{
  public:
    virtual ~IPlayInputSource() = default;
    // Judges the part's input in order and then everything up to its end.
    virtual void Judge(const PlayStretch &stretch, PlaySession &session, IPlayStepReceiver &receiver) = 0;
    // The keys of the last frame judged.
    [[nodiscard]] virtual const PlayKeyState &Keys() const noexcept = 0;
    // The end of a recorded play. Nothing for a player's, which ends some time after its last note.
    [[nodiscard]] virtual std::optional<PlayEnd> End() const noexcept = 0;
    // The sounds of a recorded play, in time order: they are scheduled on the mixer's clock at their own times, like the
    // music. Empty for a player's, whose sounds start once they are judged. Lent for the source's life.
    [[nodiscard]] virtual std::span<const AudioCueRequest> KnownCues() const noexcept = 0;
    // Puts the session where this input leaves it at `time`, earlier or later, without sounds or effects. False, with
    // nothing changed, when the input is not known beforehand (a player's).
    virtual bool MoveTo(PlaySession &session, RhythmTime time) = 0;
};

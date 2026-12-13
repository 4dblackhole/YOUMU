#pragma once
#include "Common/RhythmTypes.h"
#include "Note/Submodules/NoteTypes.h"
#include "PhantomCore.h"
#include <cstddef>
#include <cstdint>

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
    const PhantomCore::InputState &input;
    // The frame's input events [firstEvent, endEvent) belong to this part.
    std::size_t firstEvent{};
    std::size_t endEvent{};
    // The keys held at `until` are the ones held just before this event.
    std::size_t heldBeforeEvent{};
    const RhythmTimer &timer;
    // Events before this QPC time, while the clock did not run, are not judged.
    std::int64_t startTicks{};
    // Where the clock stands at the end of the part.
    RhythmTime until{};
};

// Takes the result of each step in the order the session ran them, so its sounds start before the next step.
class IPlayStepReceiver
{
  public:
    virtual void Receive(NoteProcessResult result, bool keyPressed) = 0;

  protected:
    ~IPlayStepReceiver() = default;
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
};

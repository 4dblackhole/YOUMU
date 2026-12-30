#pragma once
#include "Gauge/HpNoteKinds.h"
#include <map>
#include <span>
#include <vector>

// The part of a note recovered (above 0) or lost (below 0) at a time.
struct HpShare
{
    RhythmTime time{};
    double share{};
    // The last note of the chart settled with it. That note always gives a share, of 0 when it changes nothing.
    bool last{};
};

// The notes of a play and what each recovers or loses as its events come (HP-01.3 to HP-01.8: the GOOD
// interpolation, the weights of big notes, rolls and Buzz, POOR and BAD settling with their note). The shares are
// worked out once here, and every gauge of the play takes the same ones.
class HpNoteShares final
{
  public:
    explicit HpNoteShares(std::span<const HpNoteDefinition> notes);
    void Reset() noexcept;
    [[nodiscard]] std::size_t NoteCount() const noexcept { return notes_.size(); }
    // Adds the shares the events of one result settle to `shares`, in the order they settle.
    void Consume(const NoteProcessResult &result, bool keyPressed, std::vector<HpShare> &shares);

  private:
    void ConsumeEvent(HpNoteState &state, const NoteEvent &event, bool keyPressed, std::vector<HpShare> &shares);
    std::map<NoteId, HpNoteState> notes_;
    std::size_t settledNotes_{};
};

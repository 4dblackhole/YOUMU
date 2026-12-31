#pragma once
#include "Gauge/HpNoteShares.h"
#include "Gauge/IHpGaugeSet.h"
#include <memory>
#include <optional>
#include <span>
#include <vector>

// What a play showed of its HP from a time on.
struct HpShownPoint
{
    RhythmTime time{};
    HpShown shown;
};

// The HP of one play: the gauges its set counts for the chosen one, the highest first; none for Legacy. The notes'
// shares are worked out once and given to every gauge. Which gauge the play shows and which decides its result is asked
// of the set here and nowhere else. The play's owner holds it and lends it to the session (PlaySession::SetHp).
// The gauges' states and what they show are made when a share changes them; asking every frame allocates nothing.
class PlayHp final
{
  public:
    // set: the one `chosen` is a choice of (HpGaugeSetOf); it outlives this.
    PlayHp(const IHpGaugeSet &set, HpGaugeKind chosen, std::span<const HpNoteDefinition> notes);
    void Reset();
    void Consume(const NoteProcessResult &result, bool keyPressed);

    // The counted gauges now, the highest first; borrowed until the next Consume or Reset.
    [[nodiscard]] std::span<const HpGaugeState> States() const noexcept { return states_; }
    // What is on screen now; nothing when no gauge is counted.
    [[nodiscard]] std::optional<HpShown> Shown() const noexcept;
    // The gauge that decides the result now; nothing when no gauge is counted.
    [[nodiscard]] std::optional<HpGaugeState> Judged() const noexcept;
    // Its curve; empty when no gauge is counted.
    [[nodiscard]] std::span<const HpHistoryPoint> JudgedHistory() const noexcept;
    // What the play showed since Reset: where it started (at RhythmTime::min()), then each change of it. Empty when no
    // gauge is counted.
    [[nodiscard]] std::span<const HpShownPoint> ShownHistory() const noexcept { return shown_; }
    // The play is over: every gauge it counts ended (it is empty and does not recover). Never with one among them that
    // lasts to the end, as Floating has.
    [[nodiscard]] bool RanOut() const noexcept;

  private:
    // Takes the gauges' states and what they show at `time`. notesLeft: a note of the chart has not settled yet.
    void RecordStates(RhythmTime time, bool notesLeft);
    const IHpGaugeSet &set_; // style-allow(reference-member): domain library: no engine dependency
    HpNoteShares shares_;
    std::vector<std::unique_ptr<IHpGauge>> gauges_;
    std::vector<HpGaugeState> states_; // Of gauges_, in their order.
    // The shares of the result being consumed, kept for the next one's.
    std::vector<HpShare> settled_;
    std::vector<HpShownPoint> shown_; // The last one is what shows now.
};

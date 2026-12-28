#pragma once
#include "Gauge/HpNoteShares.h"
#include "Gauge/IHpGauge.h"
#include <memory>
#include <optional>
#include <span>
#include <vector>

// What a play showed of its HP at a time: the gauge on screen and its percent.
struct HpShownPoint
{
    RhythmTime time{};
    HpGaugeKind kind{HpGaugeKind::Legacy};
    double percent{};
};

// Among the states of a play's gauges, the highest first, the one that decides the result: the first that passed,
// and the lowest when none did (HP-01). Null when there is none.
[[nodiscard]] const HpGaugeState *JudgedHpGauge(std::span<const HpGaugeState> states) noexcept;
// The one the play shows: the first that has not ended. A gauge with a clear line never ends, so the ones below it
// are not shown during the play. Null when there is none.
[[nodiscard]] const HpGaugeState *ShownHpGauge(std::span<const HpGaugeState> states) noexcept;

// The HP of one play: the gauges its option counts, the highest first. The chosen gauge alone, the four of Floating
// together, none for Legacy. The notes' shares are worked out once and given to every gauge. This is the one place
// that says which gauge the play shows and which decides its result. The play's owner holds it and lends it to the
// session (PlaySession::SetHp).
class HpGaugeSet final
{
  public:
    HpGaugeSet(HpGaugeKind chosen, std::span<const HpNoteDefinition> notes);
    void Reset();
    void Consume(const NoteProcessResult &result, bool keyPressed);

    [[nodiscard]] std::vector<HpGaugeState> States() const;
    // The gauge on screen now; nothing when no gauge is counted.
    [[nodiscard]] std::optional<HpGaugeState> Shown() const;
    // The curve of the gauge that decides the result now; empty when no gauge is counted.
    [[nodiscard]] std::span<const HpHistoryPoint> JudgedHistory() const;
    // What the play showed since Reset: where it started (at RhythmTime::min()), then each change of the gauge on
    // screen or of its percent. Empty when no gauge is counted.
    [[nodiscard]] std::span<const HpShownPoint> ShownHistory() const noexcept { return shown_; }
    // The play is over: the chosen gauge ended (it is empty and does not recover). Never with Floating, whose Normal
    // and Easy gauges last to the end.
    [[nodiscard]] bool RanOut() const;

  private:
    void RecordShown(RhythmTime time);
    HpNoteShares shares_;
    std::vector<std::unique_ptr<IHpGauge>> gauges_;
    // The shares of the result being consumed, kept for the next one's.
    std::vector<HpShare> settled_;
    std::vector<HpShownPoint> shown_;
};

#pragma once
#include "Gauge/HpLevel.h"
#include "Gauge/HpNoteKinds.h"
#include "Gauge/IHpGauge.h"
#include <map>
#include <span>

class BasicHpGauge final : public IHpGauge
{
  public:
    BasicHpGauge(HpLevel level, std::span<const HpNoteDefinition> notes);
    void Reset() noexcept override;
    void Consume(const NoteProcessResult &result, bool keyPressed) override;
    HpGaugeState State() const noexcept override;
    std::optional<std::span<const HpHistoryPoint>> History() const noexcept override { return std::span{history_}; }

  private:
    void ConsumeEvent(HpNoteState &, const NoteEvent &, bool keyPressed);
    void Apply(std::optional<double> weightedRate) noexcept;
    std::map<NoteId, HpNoteState> notes_;
    HpLevel level_;
    double increment_{}, percent_{};
    std::vector<HpHistoryPoint> history_;
};

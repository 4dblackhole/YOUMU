#include "SessionHpGauge.h"
#include "Contract/ContractFailure.h"
#include "Gauge/BasicHpGauge.h"
#include "PlaySession.h"
#include <array>
#include <span>
#include <vector>

namespace
{
using MakeHpGauge = std::unique_ptr<IHpGauge> (*)(HpLevel level, std::span<const HpNoteDefinition> notes);

template <class Gauge>
[[nodiscard]] std::unique_ptr<IHpGauge> Make(const HpLevel level, const std::span<const HpNoteDefinition> notes)
{
    return std::make_unique<Gauge>(level, notes);
}

// In HpGaugeKind order, one for each gauge HpGauges describes. Only the default gauge exists (HP-02).
constexpr std::array<MakeHpGauge, HpGauges.size()> GaugeMakers{&Make<BasicHpGauge>};
static_assert(
    [] {
        for (std::size_t i = 0; i < HpGauges.size(); ++i)
            if (static_cast<std::size_t>(HpGauges[i].kind) != i)
                return false;
        return true;
    }(),
    "HpGauges lists the gauges in HpGaugeKind order.");
} // namespace

std::unique_ptr<IHpGauge> CreateSessionHpGauge(const PlaySession &session)
{
    std::vector<HpNoteDefinition> notes;
    notes.reserve(session.PlayableNoteCount());
    for (const auto &lane : session.Gear().Lanes())
        for (const auto &note : lane.Notes())
            notes.push_back({note.Id(), note.Accuracy().target, note.Profile().HalfWindow(JudgementGrade::Great),
                             note.Profile().HalfWindow(JudgementGrade::Good)});
    const auto index = static_cast<std::size_t>(session.Options().hpGauge);
    if (index >= GaugeMakers.size())
        FailContract("Unknown HP gauge.");
    return GaugeMakers[index](session.HealthLevel(), notes);
}

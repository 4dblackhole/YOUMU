#include "SessionHpGauge.h"
#include "Gauge/BasicHpGauge.h"
#include "PlaySession.h"
#include <stdexcept>
#include <vector>

std::unique_ptr<IHpGauge> CreateSessionHpGauge(const PlaySession &session)
{
    std::vector<HpNoteDefinition> notes;
    notes.reserve(session.PlayableNoteCount());
    for (const auto &lane : session.Gear().Lanes())
        for (const auto &note : lane.Notes())
            notes.push_back({note.Id(), note.Accuracy().target, note.Profile().HalfWindow(JudgementGrade::Great),
                             note.Profile().HalfWindow(JudgementGrade::Good)});
    // Only the default gauge exists (HP-02).
    switch (session.Options().hpGauge) // style-allow(enum-switch): the one place that makes a gauge from its kind
    {
    case HpGaugeKind::Default:
        return std::make_unique<BasicHpGauge>(session.HealthLevel(), notes);
    }
    throw std::invalid_argument("Unknown HP gauge."); // style-allow(throw): PlayOptions::Problem refused it already
}

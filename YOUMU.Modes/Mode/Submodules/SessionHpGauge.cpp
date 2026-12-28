#include "SessionHpGauge.h"
#include "PlaySession.h"
#include <vector>

HpGaugeSet CreateSessionHp(const PlaySession &session)
{
    std::vector<HpNoteDefinition> notes;
    notes.reserve(session.PlayableNoteCount());
    for (const auto &lane : session.Gear().Lanes())
        for (const auto &note : lane.Notes())
            notes.push_back({note.Id(), note.Accuracy().target, note.Profile().HalfWindow(JudgementGrade::Great),
                             note.Profile().HalfWindow(JudgementGrade::Good)});
    return HpGaugeSet(session.Options().hpGauge, notes);
}

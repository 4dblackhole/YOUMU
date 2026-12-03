#pragma once
#include "Mode/PlayOptions.h"
#include "TaikoNoteDefinition.h"
#include "TaikoNoteKinds.h"
#include "TaikoNoteOptions.h"
#include <random>

// Called once per accepted logical note, after long-note pairing. Mirror is
// applied first; Random then attempts a uniform assignment within that group.
class TaikoNoteTransform final
{
  public:
    explicit TaikoNoteTransform(const PlayOptions &options)
        : mirror_(options.mirror), randomize_(options.random.enabled),
          randomAttemptProbability_(options.random.attemptProbability), random_(options.random.seed)
    {
    }
    void Apply(PatternNote &note)
    {
        // Only a note with a Don/Kat side (a small, big or Buzz note with a readable Action) draws.
        const ITaikoNoteKind &kind = TaikoNoteKindOf(note.keyType);
        const std::optional<bool> side = kind.KatSide(note);
        if (!side.has_value())
            return;
        bool kat = *side;
        if (mirror_)
            kat = !kat;
        if (randomize_)
        {
            // Defined draws avoid implementation-specific uniform distributions.
            const double draw = static_cast<double>(random_() >> 11) * 0x1.0p-53;
            if (draw < randomAttemptProbability_)
                kat = (random_() & 1) != 0;
        }
        kind.SetKatSide(note, kat);
    }

  private:
    const bool mirror_;
    const bool randomize_;
    const double randomAttemptProbability_;
    std::mt19937_64 random_;
};

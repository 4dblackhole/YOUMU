#pragma once
#include "Taiko/TaikoMode.h"
#include "Model/Submodules/CompiledChart.h"
#include "Note/Submodules/NoteSoundPolicy.h"
#include <memory>
#include <optional>

class EffectLookup;
class TaikoNoteTransform;
class TaikoResultCollector;

class TaikoSessionBuilder final
{
  public:
    static ModeLoadResult CreateSession(const PatternDocument &pattern, const EffectDocument &effects,
                                        const PlaySessionOptions &options, ModeInputLayout inputLayout,
                                        std::stop_token stop = {});

  private:
    // What the note helpers share while CreateSession adds notes; every reference is borrowed from CreateSession's
    // locals for that call.
    struct NoteBuild
    {
        PlaySession &session;
        Lane &lane;
        TaikoResultCollector &collector;
        TaikoNoteTransform &transform;
        const MusicalTimeline &timeline;
        const EffectLookup &effects;
        const AccuracyRange &defaultRange;
        const AccuracyRange &syncopationRange;
        std::vector<Diagnostic> &diagnostics;
        NoteId nextId{1};
        // The long-note start waiting for its end.
        std::optional<CompiledPatternNote> longNoteHead;
        // The Syncopation range inside a Syncopation zone, the default one elsewhere.
        [[nodiscard]] const AccuracyRange &RangeAt(MusicalPosition position) const;
    };
    [[nodiscard]] static std::unique_ptr<TaikoResultCollector> MakeCollector(const PatternDocument &pattern,
                                                                             const PlaySessionOptions &options,
                                                                             JudgeLevel judgeLevel,
                                                                             const PlaySession &session,
                                                                             std::size_t noteCount);
    // Gives each note its NoteSpeed multiplier and chart hit sound; false after the diagnostic for a note naming
    // an undefined hit sound or for a NoteSpeed curve with no value at a note (EffectLookup::Value).
    [[nodiscard]] static bool ApplyNoteEffects(std::vector<CompiledPatternNote> &compiled, const EffectDocument &effects,
                                               const EffectLookup &effectLookup, std::vector<Diagnostic> &diagnostics);
    static void OpenLongNote(const CompiledPatternNote &head, NoteBuild &build);
    static void PairLongNote(const CompiledPatternNote &tail, NoteBuild &build);
    static void AddTapNote(const CompiledPatternNote &compiledNote, NoteBuild &build);
    static void ConfigureInput(PlaySession &session, TaikoResultCollector &collector, ModeInputLayout inputLayout,
                               const PlayOptions &play);
    static void AddLongNote(const CompiledPatternNote &head,
                            const CompiledPatternNote &tail,
                            const MusicalTimeline &timeline,
                            const AccuracyRange &profile,
                            Lane &lane, PlaySession &session, NoteId &nextId,
                            std::vector<Diagnostic> &diagnostics);
    [[nodiscard]] static std::unique_ptr<const INoteSoundPolicy> MakeTapSoundPolicy(
        std::string soundId);
    [[nodiscard]] static std::unique_ptr<const INoteSoundPolicy> MakeBigSoundPolicy(
        std::string soundId);
    [[nodiscard]] static std::unique_ptr<const INoteSoundPolicy> MakeTickSoundPolicy(
        const std::string &soundId);
    [[nodiscard]] static std::unique_ptr<const INoteSoundPolicy> MakeBalloonSoundPolicy(
        std::string soundId);
    [[nodiscard]] static std::unique_ptr<const INoteSoundPolicy> MakeAlternatingSoundPolicy(
        const std::string &soundId);
};

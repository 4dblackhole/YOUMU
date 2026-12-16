#pragma once
#include "Taiko/TaikoMode.h"
#include "Model/Submodules/CompiledChart.h"
#include "Note/Submodules/NoteSoundPolicy.h"
#include <memory>
#include <string>
#include <string_view>

class EffectLookup;
struct LongNoteRole;
struct TaikoResolvedNotes;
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
    // The head or tail chart.notes[index]: what the long-note rule made of it decides what play builds.
    static void ReportOverlappedHead(std::size_t index, const TaikoResolvedNotes &chart, NoteBuild &build);
    static void PairLongNote(std::size_t index, const TaikoResolvedNotes &chart, NoteBuild &build);
    [[nodiscard]] static bool IsUnendedHead(const TaikoResolvedNotes &chart, std::size_t index);
    // "Removed a long note that <why>", naming the end line removed with it.
    [[nodiscard]] static std::string RemovedLongNoteMessage(const TaikoResolvedNotes &chart, const LongNoteRole &role,
                                                            std::string_view why);
    static void AddTapNote(const CompiledPatternNote &compiledNote, NoteBuild &build);
    // Why the player's keys cannot play with these options, or nothing once the session takes them.
    [[nodiscard]] static std::optional<std::string> ConfigureInput(PlaySession &session, ModeInputLayout inputLayout,
                                                                   const PlayOptions &play);
    static void AddLongNote(const CompiledPatternNote &head,
                            const CompiledPatternNote &tail,
                            const MusicalTimeline &timeline,
                            const AccuracyRange &profile,
                            Lane &lane, PlaySession &session, NoteId &nextId,
                            std::vector<Diagnostic> &diagnostics);
};

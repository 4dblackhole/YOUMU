#pragma once
#include "Model/Submodules/CompiledChart.h"
#include "Note/Submodules/INoteRule.h"
#include "Note/Submodules/NoteSoundPolicy.h"
#include "Taiko/Results/TaikoPlayResult.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include "Timing/MusicalTimeline.h"
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The rule and sound policy that become one RuleBasedNote.
struct TaikoNoteParts
{
    std::unique_ptr<INoteRule> rule;
    std::unique_ptr<const INoteSoundPolicy> soundPolicy;
};

struct TaikoLongNoteParts
{
    TaikoNoteParts note;
    std::vector<RhythmTime> tickTimes;
    // The Buzz side, which picks its visual; empty for the other long notes.
    std::optional<TaikoAction> buzzAction;
};

// Receives the editor preview's ideal hit sound cues; BuildTaikoAudioPreview owns the list.
class ITaikoPreviewCues
{
  public:
    virtual void Append(const PatternNote &note, TaikoAction action, RhythmTime time, bool big) = 0;
    // An option the play build reports as a diagnostic; the preview stops at the first one.
    virtual void Reject(std::string reason) = 0;

  protected:
    ~ITaikoPreviewCues() = default;
};

// What one Taiko note type does in play, in the editor preview, under Mirror and Random, and in the result.
// TaikoNoteDefinitions points each persisted type at its kind; TaikoNoteKindOf finds it.
class ITaikoNoteKind
{
  public:
    virtual ~ITaikoNoteKind() = default;
    // An ordinary (Down) note of this type, after Mirror and Random.
    [[nodiscard]] virtual TaikoNoteParts MakeTapNote(const PatternNote &source, InternedNameTable &names) const = 0;
    // A long note from head to tail. Nothing, after the type's diagnostics, when its options are invalid or the
    // type has no long form.
    [[nodiscard]] virtual std::optional<TaikoLongNoteParts> MakeLongNote(const CompiledPatternNote &head,
                                                                         const CompiledPatternNote &tail,
                                                                         const MusicalTimeline &timeline,
                                                                         std::vector<Diagnostic> &diagnostics,
                                                                         InternedNameTable &names) const = 0;
    // Whether play and the preview can compute the ticks (or default hit count) of a long note of this type from head
    // to tail exactly; GAME-06 drops one they cannot. True for a type with no long form.
    [[nodiscard]] virtual bool TicksComputable(const PatternNote &head, const PatternNote &tail,
                                               const MusicalTimeline &timeline) const = 0;
    // The Don/Kat side Mirror and Random may swap; nothing for a note they leave alone.
    [[nodiscard]] virtual std::optional<bool> KatSide(const PatternNote &note) const = 0;
    // Called only for a note KatSide answered.
    virtual void SetKatSide(PatternNote &note, bool kat) const = 0;
    virtual void AppendTapPreview(const PatternNote &note, RhythmTime time, ITaikoPreviewCues &cues) const = 0;
    // Hands an option the play build reports as a diagnostic to cues.Reject instead of appending the rest.
    virtual void AppendLongPreview(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                                   const MusicalTimeline &timeline, ITaikoPreviewCues &cues) const = 0;
    [[nodiscard]] virtual TaikoResultGroup ResultGroup() const noexcept = 0;
    // The result counts the note's accepted body ticks.
    [[nodiscard]] virtual bool CountsAcceptedTicks() const noexcept = 0;
};

// The kind of a persisted note type; an unknown type plays as a plain Kat tap and has no long form.
// Every kind lives for the whole process.
[[nodiscard]] const ITaikoNoteKind &TaikoNoteKindOf(int persistedType) noexcept;

// Steps several kinds share.
// The ordinary note a long type or an unknown type makes: a Kat tap.
[[nodiscard]] TaikoNoteParts MakeKatTapNote(const PatternNote &source, InternedNameTable &names);
// A type with no long form: reports it and makes nothing.
[[nodiscard]] std::optional<TaikoLongNoteParts> RejectLongNote(const PatternNote &head,
                                                               std::vector<Diagnostic> &diagnostics);

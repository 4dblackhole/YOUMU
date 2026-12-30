#pragma once
#include "Model/Submodules/CompiledChart.h"
#include "Model/Submodules/TimedChart.h"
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
    // Reading a YMP: the side its note options name, for a type that does not say it itself (Buzz).
    [[nodiscard]] virtual std::optional<TaikoAction> WrittenSide(const PatternNote &note) const = 0;
    // Reading a YMP: the long note from head to tail. Nothing, after the type's diagnostics, when its options are
    // invalid or the type has no long form.
    [[nodiscard]] virtual std::optional<TimedLongNote> ReadLongNote(const CompiledPatternNote &head,
                                                                    const CompiledPatternNote &tail,
                                                                    const MusicalTimeline &timeline,
                                                                    std::vector<Diagnostic> &diagnostics) const = 0;
    // Play, after Mirror and Random: an ordinary note of this type, and a long one (`note.longNote`). A chart holds a
    // long note only of a type that has a long form.
    [[nodiscard]] virtual TaikoNoteParts MakeTapNote(const TimedNote &note, InternedNameTable &names) const = 0;
    [[nodiscard]] virtual TaikoNoteParts MakeLongNote(const TimedNote &note, InternedNameTable &names) const = 0;
    // Whether play and the preview can compute the ticks (or default hit count) of a long note of this type from head
    // to tail exactly; GAME-06 drops one they cannot. True for a type with no long form.
    [[nodiscard]] virtual bool TicksComputable(const PatternNote &head, const PatternNote &tail,
                                               const MusicalTimeline &timeline) const = 0;
    // With max strokes 1 the note is judged, heard and counted as this type and only keeps its own look (GAME-02.16);
    // nothing for a type that plays as itself.
    [[nodiscard]] virtual std::optional<TaikoNoteType> OneStrokeType() const noexcept { return std::nullopt; }
    // The Don/Kat side Mirror and Random may swap; nothing for a note they leave alone.
    [[nodiscard]] virtual std::optional<bool> KatSide(const TimedNote &note) const = 0;
    // Called only for a note KatSide answered.
    virtual void SetKatSide(TimedNote &note, bool kat) const = 0;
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
[[nodiscard]] TaikoNoteParts MakeKatTapNote(const TimedNote &note, InternedNameTable &names);

#pragma once
#include "../IEditorContext.h"
#include "Model/Submodules/LongNotePairing.h"
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// The notes a Taiko play session keeps (PlayableInSourceOrder) for the Compose views, which draw them on every
// build. The long-note rule decides on the whole chart (a long note that overlaps an earlier one is dropped, even
// when the earlier one is outside the range; so is one whose ticks cannot be computed), so the document is paired
// once per revision and a range only drops what that pairing dropped. The chart file keeps the dropped notes.
// An edit that changed notes alone (IEditorDocument::LastNotePatch) is applied to what the revision before it left,
// so editing one note does not go through the whole chart again.
class TaikoPlayableNotes
{
  public:
    // The kept notes of the range in authored order. They borrow the document's notes (or this object's copies)
    // until the next call or the next change to the document. `key` names the document and its edit
    // (IEditorContext::DocumentKey); the pairing is redone when it changes.
    [[nodiscard]] std::span<const CompiledPatternNote *const> InTimeRange(const IEditorDocument &document,
                                                                          EditorDocumentKey key, RhythmTime begin,
                                                                          RhythmTime end);

  private:
    // Authored order: musical position, then source ID.
    using AuthoredKey = std::pair<MusicalPosition, std::size_t>;
    struct Endpoint
    {
        AuthoredKey key;
        LongNoteMark mark;
        // The note itself, for the kind's tick check (ITaikoNoteKind::TicksComputable).
        PatternNote note;
    };
    void Refresh(const IEditorDocument &document, EditorDocumentKey key);
    void Rebuild(const IEditorDocument &document);
    void Apply(const EditorNotePatch &patch, const MusicalTimeline &timeline);
    // Pairs the endpoints again and replaces the long-note part of dropped_.
    void PairLongNotes(const MusicalTimeline &timeline);
    [[nodiscard]] bool Dropped(std::size_t id) const;

    // The document and edit paired below.
    std::optional<EditorDocumentKey> document_;
    // Every long-note endpoint in authored order.
    std::vector<Endpoint> endpoints_;
    // Source IDs the pairing drops, and those of ordinary notes inside a removed timing span; both sorted.
    std::vector<std::size_t> droppedLong_, inactive_;
    // Storage reused by every call for the range found.
    std::vector<const CompiledPatternNote *> range_;
};

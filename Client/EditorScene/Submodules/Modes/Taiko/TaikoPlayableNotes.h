#pragma once
#include "../IEditorContext.h"
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// The notes a Taiko play session keeps (PlayableInSourceOrder) for the Compose views, which draw them on every
// build. The long-note rule decides on the whole chart (a long note that overlaps an earlier one is dropped, even
// when the earlier one is outside the range), so the document is paired once per revision and a range only drops
// what that pairing dropped. The chart file keeps the dropped notes.
class TaikoPlayableNotes
{
  public:
    // The kept notes of the range in authored order. They borrow the document's notes (or this object's copies)
    // until the next call or the next change to the document. `key` names the document and its edit
    // (IEditorContext::DocumentKey); the pairing is redone when it changes.
    [[nodiscard]] std::span<const CompiledPatternNote *const> InTimeRange(const IEditorDocument &document,
                                                                          EditorDocumentKey key, RhythmTime begin,
                                                                          RhythmTime end);
    // Heads and ordinary notes kept from the start of the chart up to `now`, and the time of the last of them in
    // authored order.
    struct Reached
    {
        int count{};
        std::optional<RhythmTime> last;
    };
    [[nodiscard]] Reached ReachedBy(const IEditorDocument &document, EditorDocumentKey key, RhythmTime now);

  private:
    void Refresh(const IEditorDocument &document, EditorDocumentKey key);

    // The document and edit paired below.
    std::optional<EditorDocumentKey> document_;
    // Source IDs the whole-chart pairing drops, sorted.
    std::vector<std::size_t> dropped_;
    // The kept heads and ordinary notes by time; `lastInOrder` is the time of the latest one in authored order
    // among this entry and those before it.
    struct ReachedNote
    {
        RhythmTime timing;
        RhythmTime lastInOrder;
    };
    std::vector<ReachedNote> reached_;
    // Storage reused by every call for the range found.
    std::vector<const CompiledPatternNote *> range_;
};

#pragma once
#include "../IEditorContext.h"
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// The notes a Taiko play session keeps (PlayableInSourceOrder) for the Compose views, which draw them on every
// build. When no long note overlaps another, pairing never depends on which notes a range holds, so the document
// is paired once per revision and a range only drops what that pairing dropped. A chart with overlapping long
// notes (its file can hold them) pairs each range as before, from copies of the range.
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
    // Nothing for a chart whose pairing depends on the range; count those from InTimeRange.
    [[nodiscard]] std::optional<Reached> ReachedBy(const IEditorDocument &document, EditorDocumentKey key,
                                                   RhythmTime now);

  private:
    void Refresh(const IEditorDocument &document, EditorDocumentKey key);

    // The document and edit paired below.
    std::optional<EditorDocumentKey> document_;
    bool rangeIndependent_{};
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
    // Storage reused by every call: the range found, and the copies the overlapping-chart path pairs.
    std::vector<const CompiledPatternNote *> range_;
    std::vector<CompiledPatternNote> copies_;
};

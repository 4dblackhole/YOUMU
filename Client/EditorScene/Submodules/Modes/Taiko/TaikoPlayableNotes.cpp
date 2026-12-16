#include "TaikoPlayableNotes.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include "Taiko/Submodules/TaikoNoteKinds.h"
#include <algorithm>
#include <limits>

namespace
{
    // The whole chart.
    constexpr RhythmTime EarliestTime{std::numeric_limits<RhythmTime::rep>::min() / 2};
    constexpr RhythmTime LatestTime{std::numeric_limits<RhythmTime::rep>::max()};

    // PlayableInSourceOrder's order.
    bool AuthoredBefore(const CompiledPatternNote *a, const CompiledPatternNote *b)
    {
        return std::pair{a->note.position, a->note.sourceOrder} < std::pair{b->note.position, b->note.sourceOrder};
    }

    bool IsOrdinary(const CompiledPatternNote &note)
    {
        return note.note.actionType == static_cast<int>(TaikoPatternAction::Down);
    }
    bool IsTail(const CompiledPatternNote &note)
    {
        return note.note.actionType == static_cast<int>(TaikoPatternAction::LongNoteEnd);
    }
    // What ResolveTaikoNotes calls an endpoint; a note of an unsupported action is not one.
    bool IsEndpoint(const CompiledPatternNote &note)
    {
        return IsTail(note) || note.note.actionType == static_cast<int>(TaikoPatternAction::LongNoteStart);
    }
    std::pair<MusicalPosition, std::size_t> KeyOf(const CompiledPatternNote &note)
    {
        return {note.note.position, note.note.sourceOrder};
    }
    LongNoteMark MarkOf(const CompiledPatternNote &note)
    {
        return {IsTail(note) ? LongNoteEndpoint::Tail : LongNoteEndpoint::Head, note.note.keyType, note.timing};
    }
    void InsertSorted(std::vector<std::size_t> &ids, const std::size_t id)
    {
        ids.insert(std::ranges::lower_bound(ids, id), id);
    }
    void EraseSorted(std::vector<std::size_t> &ids, const std::size_t id)
    {
        const auto found = std::ranges::lower_bound(ids, id);
        if (found != ids.end() && *found == id)
            ids.erase(found);
    }
} // namespace

void TaikoPlayableNotes::Refresh(const IEditorDocument &document, const EditorDocumentKey key)
{
    if (document_ == key)
        return;
    const auto *patch = document.LastNotePatch();
    const bool previousEdit = document_ && document_->generation == key.generation && document_->revision + 1 == key.revision;
    if (previousEdit && patch != nullptr && patch->revision == key.revision)
        Apply(*patch, document.Timeline());
    else
        Rebuild(document);
    document_ = key;
}

void TaikoPlayableNotes::Rebuild(const IEditorDocument &document)
{
    endpoints_.clear();
    inactive_.clear();
    document.NotesInTimeRange(EarliestTime, LatestTime, range_);
    for (const auto *note : range_)
    {
        if (IsEndpoint(*note))
            endpoints_.push_back({KeyOf(*note), MarkOf(*note), note->note});
        else if (IsOrdinary(*note) && !note->positionActive)
            inactive_.push_back(note->note.sourceOrder);
    }
    std::ranges::sort(endpoints_, {}, &Endpoint::key);
    std::ranges::sort(inactive_);
    PairLongNotes(document.Timeline());
}

void TaikoPlayableNotes::Apply(const EditorNotePatch &patch, const MusicalTimeline &timeline)
{
    bool longNotes = false;
    for (const auto &note : patch.removed)
    {
        EraseSorted(inactive_, note.note.sourceOrder);
        if (!IsEndpoint(note))
            continue;
        longNotes = true;
        const auto found = std::ranges::lower_bound(endpoints_, KeyOf(note), {}, &Endpoint::key);
        if (found != endpoints_.end() && found->key == KeyOf(note))
            endpoints_.erase(found);
    }
    // The heads the pairing keeps can change with any long note, also ones the edit did not touch.
    for (const auto &note : patch.added)
    {
        if (IsEndpoint(note))
        {
            longNotes = true;
            const auto key = KeyOf(note);
            endpoints_.insert(std::ranges::lower_bound(endpoints_, key, {}, &Endpoint::key),
                              {key, MarkOf(note), note.note});
        }
        else if (IsOrdinary(note) && !note.positionActive)
            InsertSorted(inactive_, note.note.sourceOrder);
    }
    if (longNotes)
        PairLongNotes(timeline);
}

void TaikoPlayableNotes::PairLongNotes(const MusicalTimeline &timeline)
{
    std::vector<LongNoteMark> marks;
    marks.reserve(endpoints_.size());
    for (const auto &endpoint : endpoints_)
        marks.push_back(endpoint.mark);
    // Play's tick check (ResolveTaikoNotes): the marks and endpoints_ share indices.
    const auto computable = [this, &timeline](const std::size_t head, const std::size_t tail)
    {
        const auto &tailNote = endpoints_[tail].note;
        return TaikoNoteKindOf(tailNote.keyType).TicksComputable(endpoints_[head].note, tailNote, timeline);
    };
    const auto roles = ResolveLongNotes(marks, computable);
    droppedLong_.clear();
    for (std::size_t index = 0; index < roles.size(); ++index)
        if (roles[index].fate != LongNoteFate::Played && roles[index].fate != LongNoteFate::Unmatched)
            droppedLong_.push_back(endpoints_[index].key.second);
    std::ranges::sort(droppedLong_);
}

bool TaikoPlayableNotes::Dropped(const std::size_t id) const
{
    return std::ranges::binary_search(droppedLong_, id) || std::ranges::binary_search(inactive_, id);
}

std::span<const CompiledPatternNote *const> TaikoPlayableNotes::InTimeRange(const IEditorDocument &document,
                                                                            const EditorDocumentKey key,
                                                                            RhythmTime begin, RhythmTime end)
{
    Refresh(document, key);
    document.NotesInTimeRange(begin, end, range_);
    std::ranges::sort(range_, AuthoredBefore);
    std::erase_if(range_, [this](const auto *note) { return Dropped(note->note.sourceOrder); });
    return range_;
}

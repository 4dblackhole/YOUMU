#include "TaikoPlayableNotes.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include <algorithm>
#include <limits>

namespace
{
    // The earliest time the Preview has ever asked for: the whole chart before its cursor.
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
        Apply(*patch);
    else
        Rebuild(document);
    document_ = key;
}

void TaikoPlayableNotes::Rebuild(const IEditorDocument &document)
{
    endpoints_.clear();
    inactive_.clear();
    reached_.clear();
    document.NotesInTimeRange(EarliestTime, LatestTime, range_);
    for (const auto *note : range_)
    {
        if (IsEndpoint(*note))
            endpoints_.push_back({KeyOf(*note), {IsTail(*note) ? LongNoteEndpoint::Tail : LongNoteEndpoint::Head,
                                                 note->note.keyType, note->timing}});
        else if (IsOrdinary(*note) && !note->positionActive)
            inactive_.push_back(note->note.sourceOrder);
    }
    std::ranges::sort(endpoints_, {}, &Endpoint::key);
    std::ranges::sort(inactive_);
    PairLongNotes();

    reached_.reserve(range_.size());
    for (const auto *note : range_)
        if (!IsTail(*note) && !Dropped(note->note.sourceOrder))
            reached_.push_back({note->timing, KeyOf(*note), {}, {}});
    std::ranges::sort(reached_, {}, [](const ReachedNote &note) { return std::pair{note.timing, note.key}; });
    for (std::size_t index = 0; index < reached_.size(); ++index)
    {
        auto &note = reached_[index];
        const bool latest = index == 0 || reached_[index - 1].last < note.key;
        note.last = latest ? note.key : reached_[index - 1].last;
        note.lastTiming = latest ? note.timing : reached_[index - 1].lastTiming;
    }
}

void TaikoPlayableNotes::Apply(const EditorNotePatch &patch)
{
    bool longNotes = false;
    for (const auto &note : patch.removed)
    {
        if (!IsTail(note) && !Dropped(note.note.sourceOrder))
            RemoveReached(note.timing, KeyOf(note));
        EraseSorted(inactive_, note.note.sourceOrder);
        if (!IsEndpoint(note))
            continue;
        longNotes = true;
        const auto found = std::ranges::lower_bound(endpoints_, KeyOf(note), {}, &Endpoint::key);
        if (found != endpoints_.end() && found->key == KeyOf(note))
            endpoints_.erase(found);
    }
    // The heads the pairing keeps can change with any long note, also ones the edit did not touch.
    std::vector<Endpoint> oldHeads;
    for (const auto &note : patch.added)
        longNotes |= IsEndpoint(note);
    if (longNotes)
        for (const auto &endpoint : endpoints_)
            if (endpoint.mark.endpoint == LongNoteEndpoint::Head)
                oldHeads.push_back(endpoint);
    const auto droppedBefore = longNotes ? droppedLong_ : std::vector<std::size_t>{};
    for (const auto &note : patch.added)
    {
        if (IsEndpoint(note))
        {
            const auto key = KeyOf(note);
            endpoints_.insert(std::ranges::lower_bound(endpoints_, key, {}, &Endpoint::key),
                              {key, {IsTail(note) ? LongNoteEndpoint::Tail : LongNoteEndpoint::Head, note.note.keyType,
                                     note.timing}});
        }
        else if (IsOrdinary(note) && !note.positionActive)
            InsertSorted(inactive_, note.note.sourceOrder);
    }
    if (longNotes)
        PairLongNotes();
    for (const auto &head : oldHeads)
    {
        const bool was = std::ranges::binary_search(droppedBefore, head.key.second);
        const bool is = std::ranges::binary_search(droppedLong_, head.key.second);
        if (!was && is)
            RemoveReached(head.mark.timing, head.key);
        else if (was && !is)
            AddReached(head.mark.timing, head.key);
    }
    for (const auto &note : patch.added)
        if (!IsTail(note) && !Dropped(note.note.sourceOrder))
            AddReached(note.timing, KeyOf(note));
}

void TaikoPlayableNotes::PairLongNotes()
{
    std::vector<LongNoteMark> marks;
    marks.reserve(endpoints_.size());
    for (const auto &endpoint : endpoints_)
        marks.push_back(endpoint.mark);
    const auto roles = ResolveLongNotes(marks);
    droppedLong_.clear();
    for (std::size_t index = 0; index < roles.size(); ++index)
        if (roles[index].fate == LongNoteFate::Reversed || roles[index].fate == LongNoteFate::Overlapped)
            droppedLong_.push_back(endpoints_[index].key.second);
    std::ranges::sort(droppedLong_);
}

bool TaikoPlayableNotes::Dropped(const std::size_t id) const
{
    return std::ranges::binary_search(droppedLong_, id) || std::ranges::binary_search(inactive_, id);
}

void TaikoPlayableNotes::AddReached(const RhythmTime timing, const AuthoredKey &key)
{
    const auto place = std::ranges::lower_bound(reached_, std::pair{timing, key}, {},
                                                [](const ReachedNote &note) { return std::pair{note.timing, note.key}; });
    const auto index = static_cast<std::size_t>(place - reached_.begin());
    // The entry after it keeps its own `last` until UpdateLast; this one starts as the entry before it.
    const ReachedNote before = index == 0 ? ReachedNote{timing, key, key, timing} : reached_[index - 1];
    reached_.insert(place, {timing, key, before.last, before.lastTiming});
    UpdateLast(index);
}

void TaikoPlayableNotes::RemoveReached(const RhythmTime timing, const AuthoredKey &key)
{
    const auto place = std::ranges::lower_bound(reached_, std::pair{timing, key}, {},
                                                [](const ReachedNote &note) { return std::pair{note.timing, note.key}; });
    if (place == reached_.end() || place->key != key)
        return;
    const auto index = static_cast<std::size_t>(place - reached_.begin());
    reached_.erase(place);
    UpdateLast(index);
}

void TaikoPlayableNotes::UpdateLast(const std::size_t index)
{
    for (std::size_t i = index; i < reached_.size(); ++i)
    {
        auto &note = reached_[i];
        const bool latest = i == 0 || reached_[i - 1].last < note.key;
        const auto last = latest ? note.key : reached_[i - 1].last;
        const auto lastTiming = latest ? note.timing : reached_[i - 1].lastTiming;
        // The entry at `index` may be new, so only a later one tells that nothing changes any more.
        if (i != index && note.last == last && note.lastTiming == lastTiming)
            return;
        note.last = last;
        note.lastTiming = lastTiming;
    }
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

TaikoPlayableNotes::Reached TaikoPlayableNotes::ReachedBy(const IEditorDocument &document,
                                                          const EditorDocumentKey key, RhythmTime now)
{
    Refresh(document, key);
    const auto end = std::ranges::upper_bound(reached_, now, {}, &ReachedNote::timing);
    if (end == reached_.begin())
        return Reached{};
    return Reached{static_cast<int>(end - reached_.begin()), std::prev(end)->lastTiming};
}

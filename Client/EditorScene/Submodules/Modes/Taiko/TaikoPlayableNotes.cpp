#include "TaikoPlayableNotes.h"
#include "Taiko/Submodules/TaikoChartNotes.h"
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

    // True when each long-note head is followed in authored order by its own tail before any other head or tail.
    // PlayableInSourceOrder then decides every note from the note alone (ordinary) or from its pair, and every range
    // query holds whole pairs, so a range keeps what the whole chart keeps.
    bool PairsIndependently(std::span<const CompiledPatternNote *const> inAuthoredOrder)
    {
        std::optional<int> open;
        for (const auto *note : inAuthoredOrder)
        {
            const auto action = note->note.actionType;
            if (action == 1)
            {
                if (open)
                    return false;
                open = note->note.keyType;
            }
            else if (action == 2 && open)
            {
                if (*open != note->note.keyType)
                    return false;
                open.reset();
            }
        }
        return true;
    }
} // namespace

void TaikoPlayableNotes::Refresh(const IEditorDocument &document, const EditorDocumentKey key)
{
    if (document_ == key)
        return;
    document_ = key;
    dropped_.clear();
    reached_.clear();
    document.NotesInTimeRange(EarliestTime, LatestTime, range_);
    std::ranges::sort(range_, AuthoredBefore);
    rangeIndependent_ = PairsIndependently(range_);
    if (!rangeIndependent_)
        return;
    std::vector<CompiledPatternNote> all;
    all.reserve(range_.size());
    for (const auto *note : range_)
        all.push_back(*note);
    const auto kept = PlayableInSourceOrder(std::move(all));

    std::vector<std::size_t> keptIds;
    keptIds.reserve(kept.size());
    for (const auto &note : kept)
        keptIds.push_back(note.note.sourceOrder);
    std::ranges::sort(keptIds);
    for (const auto *note : range_)
        if (!std::ranges::binary_search(keptIds, note->note.sourceOrder))
            dropped_.push_back(note->note.sourceOrder);
    std::ranges::sort(dropped_);

    // Kept heads and ordinary notes with their authored index, then by time with the latest index so far.
    std::vector<std::pair<RhythmTime, std::size_t>> byTime;
    for (std::size_t index = 0; index < kept.size(); ++index)
        if (kept[index].note.actionType != 2)
            byTime.emplace_back(kept[index].timing, index);
    std::ranges::sort(byTime);
    reached_.reserve(byTime.size());
    std::optional<std::pair<std::size_t, RhythmTime>> latest;
    for (const auto &[timing, index] : byTime)
    {
        if (!latest || index > latest->first)
            latest.emplace(index, timing);
        reached_.push_back({timing, latest->second});
    }
}

std::span<const CompiledPatternNote *const> TaikoPlayableNotes::InTimeRange(const IEditorDocument &document,
                                                                            const EditorDocumentKey key,
                                                                            RhythmTime begin, RhythmTime end)
{
    Refresh(document, key);
    document.NotesInTimeRange(begin, end, range_);
    if (!rangeIndependent_)
    {
        copies_.clear();
        copies_.reserve(range_.size());
        for (const auto *note : range_)
            copies_.push_back(*note);
        copies_ = PlayableInSourceOrder(std::move(copies_));
        range_.clear();
        for (const auto &note : copies_)
            range_.push_back(&note);
        return range_;
    }
    std::ranges::sort(range_, AuthoredBefore);
    std::erase_if(range_, [this](const auto *note) { return std::ranges::binary_search(dropped_, note->note.sourceOrder); });
    return range_;
}

std::optional<TaikoPlayableNotes::Reached> TaikoPlayableNotes::ReachedBy(const IEditorDocument &document,
                                                                         const EditorDocumentKey key, RhythmTime now)
{
    Refresh(document, key);
    if (!rangeIndependent_)
        return std::nullopt;
    const auto end = std::ranges::upper_bound(reached_, now, {}, &ReachedNote::timing);
    if (end == reached_.begin())
        return Reached{};
    return Reached{static_cast<int>(end - reached_.begin()), std::prev(end)->lastInOrder};
}

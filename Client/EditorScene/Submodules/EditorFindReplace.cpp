#include "EditorFindReplace.h"
#include "EditorNoteIds.h"
#include "EditorValueParsing.h"
#include <algorithm>
#include <set>

bool NotePattern::Usable() const noexcept
{
    if (notes.empty() || begin >= end)
        return false;
    return notes.begin()->first >= begin && notes.rbegin()->first <= end;
}

namespace
{
    struct ShortNote
    {
        Rational at;
        int key{};
        std::size_t id{};
    };
    struct LongSpan
    {
        Rational head, tail;
        std::vector<std::size_t> ids;
    };
    // The chart in whole notes: short notes by position and the spans of long notes.
    struct ChartNotes
    {
        std::vector<ShortNote> shorts;
        std::vector<LongSpan> longs;
    };

    ChartNotes CollectNotes(const IEditorDocument &document)
    {
        const auto &timeline = document.Timeline();
        ChartNotes chart;
        for (const auto &note : document.Pattern().notes)
        {
            if (note.actionType == 0)
            {
                chart.shorts.push_back({timeline.PositionToWholeNotes(note.position), note.keyType, note.sourceOrder});
                continue;
            }
            if (note.actionType != 1)
                continue;
            // An unpaired head still occupies its own position.
            const auto pair = document.FindNote(note.sourceOrder);
            LongSpan span{timeline.PositionToWholeNotes(note.position), {}, {note.sourceOrder}};
            span.tail = span.head;
            if (pair && pair->tail)
            {
                span.tail = timeline.PositionToWholeNotes(pair->tail->note.position);
                span.ids.push_back(pair->tail->note.sourceOrder);
            }
            chart.longs.push_back(std::move(span));
        }
        std::ranges::sort(chart.shorts, {}, &ShortNote::at);
        return chart;
    }

    bool TouchesLongNote(const ChartNotes &chart, const Rational &first, const Rational &last)
    {
        return std::ranges::any_of(chart.longs, [&](const LongSpan &span) { return span.head <= last && first <= span.tail; });
    }

    // `cells` cells of the pattern in whole notes, or why the product has no exact value.
    std::variant<Rational, EditorMessage> CellSpan(const NotePattern &pattern, const int cells)
    {
        Rational span;
        if (auto refused = Assign(span, pattern.CellLength().TryMultiply(cells), RationalProductOverflow()))
            return std::move(*refused);
        return span;
    }

    // A window's matched note IDs, none when it does not match, or why its positions cannot be computed.
    using WindowMatch = std::variant<std::optional<std::vector<std::size_t>>, EditorMessage>;

    // The window [first, last] holds exactly the pattern's notes; `offsets` are theirs from the window start, in the
    // pattern's order.
    WindowMatch MatchWindow(const ChartNotes &chart, const NotePattern &pattern, const std::vector<Rational> &offsets,
                            const Rational &first, const Rational &last)
    {
        if (TouchesLongNote(chart, first, last))
            return std::nullopt;
        const auto from = std::ranges::lower_bound(chart.shorts, first, {}, &ShortNote::at);
        const auto to = std::ranges::upper_bound(chart.shorts, last, {}, &ShortNote::at);
        if (static_cast<std::size_t>(to - from) != pattern.notes.size())
            return std::nullopt;
        std::vector<std::size_t> ids;
        auto expected = pattern.notes.begin();
        auto offset = offsets.begin();
        for (auto note = from; note != to; ++note, ++expected, ++offset)
        {
            Rational at;
            if (auto refused = Assign(at, first.TryAdd(*offset), RationalSumOverflow()))
                return std::move(*refused);
            if (note->at != at || note->key != expected->second)
                return std::nullopt;
            ids.push_back(note->id);
        }
        return ids;
    }

    // Whether the window lies inside the scope, or why the scope's edges cannot be computed.
    std::variant<bool, EditorMessage> InScope(const IEditorDocument &document, const PatternScope &scope,
                                              const Rational &first, const Rational &last)
    {
        if (!scope)
            return true;
        const auto &timeline = document.Timeline();
        const auto begin = timeline.TryWholeNotes(scope->first);
        const auto end = timeline.TryWholeNotes(scope->second);
        if (!begin || !end)
            return EditorMessage::Keyed("Editor.errors.fractionTooFine");
        return *begin <= first && last <= *end;
    }
} // namespace

bool MoveWindowEdge(NotePattern &pattern, const bool begin, const int cell) noexcept
{
    const auto edges = std::pair{pattern.begin, pattern.end};
    if (begin)
        pattern.begin = std::min(cell, pattern.end - 1);
    else
        pattern.end = std::max(cell, pattern.begin + 1);
    return edges != std::pair{pattern.begin, pattern.end};
}

std::variant<std::vector<PatternMatch>, EditorMessage> FindNotePattern(const IEditorDocument &document,
                                                                       const NotePattern &pattern,
                                                                       const PatternScope &scope)
{
    if (!pattern.Usable())
        return std::vector<PatternMatch>{};
    const auto chart = CollectNotes(document);
    std::vector<Rational> offsets;
    for (const auto &[cell, key] : pattern.notes)
        if (auto refused = Assign(offsets.emplace_back(), CellSpan(pattern, cell - pattern.begin)))
            return std::move(*refused);
    const auto firstKey = pattern.notes.begin()->second;
    const auto &lead = offsets.front();
    Rational length;
    if (auto refused = Assign(length, CellSpan(pattern, pattern.end - pattern.begin)))
        return std::move(*refused);
    std::vector<PatternMatch> matches;
    std::set<std::size_t> taken;
    // Every note of the first pattern key may start a window; earlier matches win shared notes.
    for (const auto &candidate : chart.shorts)
    {
        if (candidate.key != firstKey || taken.contains(candidate.id))
            continue;
        Rational first, last;
        if (auto refused = Assign(first, candidate.at.TrySubtract(lead), RationalSumOverflow()))
            return std::move(*refused);
        if (auto refused = Assign(last, first.TryAdd(length), RationalSumOverflow()))
            return std::move(*refused);
        // The window, leading blank included, starts at or after the chart's first measure.
        if (first < Rational{})
            continue;
        bool inside{};
        if (auto refused = Assign(inside, InScope(document, scope, first, last)))
            return std::move(*refused);
        if (!inside)
            continue;
        std::optional<std::vector<std::size_t>> ids;
        if (auto refused = Assign(ids, MatchWindow(chart, pattern, offsets, first, last)))
            return std::move(*refused);
        if (!ids)
            continue;
        const bool shared = std::ranges::any_of(*ids, [&taken](std::size_t id) { return taken.contains(id); });
        if (shared)
            continue;
        taken.insert(ids->begin(), ids->end());
        matches.push_back({first, std::move(*ids)});
    }
    return matches;
}

std::variant<PatternDocument, EditorMessage> ReplaceNotePattern(const IEditorDocument &document,
                                                                const NotePattern &replacement,
                                                                std::span<const PatternMatch> matches)
{
    if (replacement.notes.empty() || replacement.begin >= replacement.end)
        return EditorMessage::Keyed("Editor.errors.replacementEmpty");
    const auto &timeline = document.Timeline();
    auto pattern = document.Pattern();
    std::set<std::size_t> removed;
    for (const auto &match : matches)
        removed.insert(match.notes.begin(), match.notes.end());
    const auto chart = CollectNotes(document);
    // A placed note replaces what it lands on; a later match's note replaces an earlier one's.
    std::map<Rational, int> placed;
    for (const auto &match : matches)
        for (const auto &[cell, key] : replacement.notes)
        {
            Rational offset, at;
            if (auto refused = Assign(offset, CellSpan(replacement, cell - replacement.begin)))
                return std::move(*refused);
            if (auto refused = Assign(at, match.begin.TryAdd(offset), RationalSumOverflow()))
                return std::move(*refused);
            placed.insert_or_assign(at, key);
        }
    for (const auto &[at, key] : placed)
    {
        for (const auto &note : chart.shorts)
            if (note.at == at)
                removed.insert(note.id);
        for (const auto &span : chart.longs)
            if (span.head <= at && at <= span.tail)
                removed.insert(span.ids.begin(), span.ids.end());
    }
    // New IDs follow every ID the chart held, removed notes included, as before the removal.
    auto firstId = NewNoteIds(pattern, placed.size());
    if (auto *const exhausted = std::get_if<EditorMessage>(&firstId))
        return std::move(*exhausted);
    std::size_t nextId = std::get<std::size_t>(firstId);
    std::erase_if(pattern.notes, [&removed](const PatternNote &note) { return removed.contains(note.sourceOrder); });
    for (const auto &[at, key] : placed)
    {
        PatternNote note;
        if (auto refused = Assign(note.position, timeline.TryPositionAtWholeNotes(at)))
            return std::move(*refused);
        note.keyType = key;
        note.sourceOrder = nextId++;
        pattern.notes.push_back(std::move(note));
    }
    return pattern;
}

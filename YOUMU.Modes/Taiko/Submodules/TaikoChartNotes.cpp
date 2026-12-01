#include "TaikoChartNotes.h"
#include "TaikoNoteDefinition.h"
#include <algorithm>
#include <utility>

namespace
{
    // The YMP action decides: every LNStart/LNEnd line is a long-note endpoint whatever its type, as play always
    // paired them. An ordinary (Down) note, or an unsupported action, is not.
    LongNoteEndpoint EndpointOf(const PatternNote &note)
    {
        const auto action = static_cast<TaikoPatternAction>(note.actionType);
        if (action == TaikoPatternAction::LongNoteStart)
            return LongNoteEndpoint::Head;
        if (action == TaikoPatternAction::LongNoteEnd)
            return LongNoteEndpoint::Tail;
        return LongNoteEndpoint::None;
    }

    // Keeps the notes `keep` accepts, in order, and points each kept partner at its new index. A pair shares its
    // fate, so `keep` keeps both endpoints of a pair or neither.
    template <typename Keep> void KeepNotes(TaikoResolvedNotes &chart, const Keep keep)
    {
        std::vector<std::size_t> newIndex(chart.notes.size());
        std::size_t output = 0;
        for (std::size_t i = 0; i < chart.notes.size(); ++i)
        {
            newIndex[i] = output;
            if (keep(chart.roles[i]))
                ++output;
        }
        output = 0;
        for (std::size_t i = 0; i < chart.notes.size(); ++i)
        {
            if (!keep(chart.roles[i]))
                continue;
            auto role = chart.roles[i];
            if (role.partner)
                role.partner = newIndex[*role.partner];
            if (output != i)
                chart.notes[output] = std::move(chart.notes[i]);
            chart.roles[output] = role;
            chart.insideLongNote[output] = chart.insideLongNote[i];
            ++output;
        }
        chart.notes.resize(output);
        chart.roles.resize(output);
        chart.insideLongNote.resize(output);
    }

    // Walks the chart in authored order: a Played head opens until its tail, a head no tail closes never ends.
    void MarkInsideLongNotes(TaikoResolvedNotes &chart)
    {
        std::size_t open = 0;
        bool unended = false;
        for (std::size_t i = 0; i < chart.notes.size(); ++i)
        {
            const auto endpoint = EndpointOf(chart.notes[i].note);
            const auto fate = chart.roles[i].fate;
            const bool head = endpoint == LongNoteEndpoint::Head;
            if (endpoint == LongNoteEndpoint::None)
                chart.insideLongNote[i] = open != 0 || unended;
            else if (fate == LongNoteFate::Played && head)
                ++open;
            else if (fate == LongNoteFate::Played)
                --open;
            else if (fate == LongNoteFate::Unmatched && head)
                unended = true;
        }
    }
} // namespace

TaikoResolvedNotes ResolveTaikoNotes(std::vector<CompiledPatternNote> notes)
{
    std::ranges::stable_sort(notes,
                             [](const auto &a, const auto &b)
                             {
                                 return std::pair{a.note.position, a.note.sourceOrder} <
                                        std::pair{b.note.position, b.note.sourceOrder};
                             });
    std::erase_if(notes, [](const CompiledPatternNote &note) {
        return note.note.actionType == static_cast<int>(TaikoPatternAction::Down) && !note.positionActive;
    });
    std::vector<LongNoteMark> marks;
    marks.reserve(notes.size());
    for (const auto &note : notes)
        marks.push_back({EndpointOf(note.note), note.note.keyType, note.timing});
    auto roles = ResolveLongNotes(marks);
    std::vector<bool> inside(notes.size());
    TaikoResolvedNotes chart{std::move(notes), std::move(roles), std::move(inside)};
    KeepNotes(chart, [](const LongNoteRole &role) { return role.fate != LongNoteFate::Reversed; });
    MarkInsideLongNotes(chart);
    return chart;
}

std::vector<CompiledPatternNote> PlayableInSourceOrder(std::vector<CompiledPatternNote> notes)
{
    auto chart = ResolveTaikoNotes(std::move(notes));
    KeepNotes(chart, [](const LongNoteRole &role) { return role.fate != LongNoteFate::Overlapped; });
    return std::move(chart.notes);
}

#include "TaikoChartNotes.h"
#include "TaikoNoteDefinition.h"
#include "TaikoNoteKinds.h"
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
            chart.places[output] = chart.places[i];
            ++output;
        }
        chart.notes.resize(output);
        chart.roles.resize(output);
        chart.places.resize(output);
    }

    // When every Played long note ends, sorted.
    [[nodiscard]] std::vector<RhythmTime> PlayedEnds(const TaikoResolvedNotes &chart)
    {
        std::vector<RhythmTime> ends;
        for (std::size_t i = 0; i < chart.notes.size(); ++i)
            if (chart.roles[i].fate == LongNoteFate::Played && EndpointOf(chart.notes[i].note) == LongNoteEndpoint::Tail)
                ends.push_back(chart.notes[i].timing);
        std::ranges::sort(ends);
        return ends;
    }

    // Walks the chart in authored order: a Played head opens until its tail, a head no tail closes never ends.
    void PlaceOrdinaryNotes(TaikoResolvedNotes &chart)
    {
        const auto ends = PlayedEnds(chart);
        // The ends of the long notes open here. More than one only when a negative delay reorders their times.
        std::vector<RhythmTime> open;
        bool unended = false;
        for (std::size_t i = 0; i < chart.notes.size(); ++i)
        {
            const auto endpoint = EndpointOf(chart.notes[i].note);
            const auto fate = chart.roles[i].fate;
            const bool head = endpoint == LongNoteEndpoint::Head;
            if (endpoint == LongNoteEndpoint::None)
            {
                const auto time = chart.notes[i].timing;
                const bool inside = std::ranges::any_of(open, [time](const RhythmTime end) { return end != time; });
                if (inside || unended)
                    chart.places[i] = LongNotePlace::Inside;
                else if (std::ranges::binary_search(ends, time))
                    chart.places[i] = LongNotePlace::AtEnd;
            }
            else if (fate == LongNoteFate::Played && head)
                open.push_back(chart.notes[*chart.roles[i].partner].timing);
            else if (fate == LongNoteFate::Played)
                open.erase(std::ranges::find(open, chart.notes[i].timing));
            else if (fate == LongNoteFate::Unmatched && head)
                unended = true;
        }
    }
} // namespace

namespace
{
    TaikoResolvedNotes Resolve(std::vector<CompiledPatternNote> notes, const MusicalTimeline &timeline)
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
        // The marks and `notes` share indices.
        const auto computable = [&notes, &timeline](const std::size_t head, const std::size_t tail)
        {
            const auto &kind = TaikoNoteKindOf(notes[tail].note.keyType);
            return kind.TicksComputable(notes[head].note, notes[tail].note, timeline);
        };
        auto roles = ResolveLongNotes(marks, computable);
        std::vector<LongNotePlace> places(notes.size(), LongNotePlace::Outside);
        TaikoResolvedNotes chart{std::move(notes), std::move(roles), std::move(places)};
        KeepNotes(chart, [](const LongNoteRole &role) { return role.fate != LongNoteFate::Reversed; });
        PlaceOrdinaryNotes(chart);
        return chart;
    }

    [[nodiscard]] bool Plays(const LongNoteRole &role)
    {
        return role.fate != LongNoteFate::Overlapped && role.fate != LongNoteFate::Uncomputable;
    }
} // namespace

TaikoResolvedNotes ResolveTaikoNotes(std::vector<CompiledPatternNote> notes, const MusicalTimeline &timeline)
{
    return Resolve(std::move(notes), timeline);
}

std::vector<PlayedNote> PlayedTaikoNotes(const TaikoResolvedNotes &chart)
{
    std::vector<PlayedNote> played;
    played.reserve(chart.notes.size());
    for (std::size_t i = 0; i < chart.notes.size(); ++i)
    {
        const auto &note = chart.notes[i].note;
        const auto time = chart.notes[i].timing;
        const auto &role = chart.roles[i];
        const bool tap = note.actionType == static_cast<int>(TaikoPatternAction::Down);
        if (tap && chart.places[i] != LongNotePlace::Inside)
            played.push_back({time, note.keyType, std::nullopt});
        else if (role.fate == LongNoteFate::Played && EndpointOf(note) == LongNoteEndpoint::Head)
            played.push_back({time, note.keyType, chart.notes[*role.partner].timing});
    }
    // A negative delay may move a note before the ones written ahead of it.
    std::ranges::stable_sort(played, {}, &PlayedNote::time);
    return played;
}

LongNoteEndNotes NotesAtLongNoteEnds(const TaikoResolvedNotes &chart)
{
    LongNoteEndNotes found;
    for (std::size_t i = 0; i < chart.notes.size(); ++i)
        if (chart.places[i] == LongNotePlace::AtEnd)
            found.emplace(chart.notes[i].note.sourceOrder, chart.notes[i].timing);
    return found;
}

std::vector<CompiledPatternNote> PlayableInSourceOrder(std::vector<CompiledPatternNote> notes,
                                                      const MusicalTimeline &timeline)
{
    auto chart = ResolveTaikoNotes(std::move(notes), timeline);
    KeepNotes(chart, Plays);
    return std::move(chart.notes);
}

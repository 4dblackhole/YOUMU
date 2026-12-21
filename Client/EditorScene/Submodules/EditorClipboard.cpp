#include "EditorNoteIds.h"
#include "EditorValueParsing.h"
#include "EditorWorkspace.h"
#include "Utility/IntervalIndex.h"
#include <array>

namespace
{
    bool Intersects(MusicalPosition a, MusicalPosition b, MusicalPosition c,
                    MusicalPosition d)
    {
        return a <= d && c <= b;
    }

    // The span Copy takes, from the first copied position to the last; items are stored as offsets from its start.
    class CopiedSpan
    {
      public:
        explicit CopiedSpan(std::optional<std::pair<MusicalPosition, MusicalPosition>> start = {}) noexcept
            : bounds_(start)
        {
        }
        void Extend(MusicalPosition first, MusicalPosition last)
        {
            if (!bounds_)
                bounds_ = {first, last};
            else
            {
                bounds_->first = std::min(bounds_->first, first);
                bounds_->second = std::max(bounds_->second, last);
            }
        }
        [[nodiscard]] bool Empty() const noexcept { return !bounds_.has_value(); }
        // How far `position` lies from the span's start, into `offset`, or why the copy cannot say it exactly (two
        // fine fractions whose difference overflows).
        [[nodiscard]] std::optional<EditorMessage> Offset(const MusicalTimeline &timeline, MusicalPosition position,
                                                          Rational &offset) const
        {
            const auto start = timeline.TryWholeNotes(bounds_->first);
            const auto at = timeline.TryWholeNotes(position);
            return Assign(offset, start && at ? at->TrySubtract(*start) : std::nullopt, RationalSumOverflow());
        }
        [[nodiscard]] std::optional<EditorMessage> Length(const MusicalTimeline &timeline, Rational &length) const
        {
            return Offset(timeline, bounds_->second, length);
        }

      private:
        std::optional<std::pair<MusicalPosition, MusicalPosition>> bounds_;
    };
} // namespace

// Notes: the selected notes (whole long notes) and the score range they were picked in.
class EditorWorkspace::NoteList final : public EditorWorkspace::ListKind
{
  public:
    Copied Copy(const EditorWorkspace &workspace) const override
    {
        CopiedSpan span(workspace.noteSelectionRange_);
        NoteClip clip;
        std::set<std::size_t> visited;
        for (const auto id : workspace.selectedNotes_)
            if (const auto note = workspace.Document().FindNote(id);
                note && visited.insert(note->head.note.sourceOrder).second)
            {
                clip.notes.push_back({note->head.note, note->tail ? std::optional{note->tail->note} : std::nullopt});
                // Whole long notes are copied even when only one endpoint was dragged.
                span.Extend(note->head.note.position, note->tail ? note->tail->note.position : note->head.note.position);
            }
        if (span.Empty())
            return {};
        const auto &timeline = workspace.Document().Timeline();
        for (auto &note : clip.notes)
        {
            if (auto refused = span.Offset(timeline, note.head.position, note.headOffset))
                return std::move(*refused);
            note.tailOffset = note.headOffset;
            const bool tailRefused = note.tail.has_value();
            if (auto refused = tailRefused ? span.Offset(timeline, note.tail->position, note.tailOffset) : std::nullopt)
                return std::move(*refused);
        }
        Clipboard clipboard{{}, std::move(clip)};
        if (auto refused = span.Length(timeline, clipboard.length))
            return std::move(*refused);
        return clipboard;
    }
    bool Holds(const Clipboard &clipboard) const noexcept override
    {
        return std::holds_alternative<NoteClip>(clipboard.items);
    }
    std::optional<BlockRefusal> Paste(EditorWorkspace &workspace, const Clipboard &clipboard, MusicalPosition anchor,
                                      bool includeBlanks) const override;
    bool HasSelection(const EditorWorkspace &workspace) const noexcept override
    {
        return !workspace.selectedNotes_.empty();
    }
    std::optional<EditorMessage> Erase(EditorWorkspace &workspace) const override
    {
        auto pattern = workspace.Document().Pattern();
        std::erase_if(pattern.notes,
                      [&workspace](const auto &note) { return workspace.selectedNotes_.contains(note.sourceOrder); });
        return workspace.Replace(std::move(pattern), workspace.Document().Effects());
    }
};

std::optional<EditorWorkspace::BlockRefusal> EditorWorkspace::NoteList::Paste(EditorWorkspace &workspace,
                                                                              const Clipboard &clipboard,
                                                                              MusicalPosition anchor,
                                                                              bool includeBlanks) const
{
    const auto &copied = std::get<NoteClip>(clipboard.items);
    const auto &document = workspace.Document();
    const auto &timeline = document.Timeline();
    MusicalPosition pasteEnd;
    if (auto refused = Assign(pasteEnd, timeline.TryAddWholeNotes(anchor, clipboard.length)))
        return std::move(*refused);
    std::vector<PatternNote> added;
    std::vector<std::pair<MusicalPosition, MusicalPosition>> intervals;
    auto pattern = document.Pattern();
    // A head each, and a tail for a long note.
    const auto tails = std::ranges::count_if(copied.notes, [](const auto &note) { return note.tail.has_value(); });
    const auto pastedIds = copied.notes.size() + static_cast<std::size_t>(tails);
    auto firstId = NewNoteIds(pattern, pastedIds);
    if (auto *const exhausted = std::get_if<EditorMessage>(&firstId))
        return std::move(*exhausted);
    std::size_t nextId = std::get<std::size_t>(firstId);
    for (const auto &note : copied.notes)
    {
        auto head = note.head;
        if (auto refused = Assign(head.position, timeline.TryAddWholeNotes(anchor, note.headOffset)))
            return std::move(*refused);
        head.sourceOrder = nextId++;
        MusicalPosition end = head.position;
        if (auto refused = note.tail ? Assign(end, timeline.TryAddWholeNotes(anchor, note.tailOffset)) : std::nullopt)
            return std::move(*refused);
        intervals.emplace_back(head.position, end);
        added.push_back(std::move(head));
        if (note.tail)
        {
            auto tail = *note.tail;
            tail.position = end;
            tail.sourceOrder = nextId++;
            added.push_back(std::move(tail));
        }
    }
    std::set<std::size_t> removed, visited;
    std::ranges::sort(intervals);
    std::vector<MusicalPosition> maximumEnds;
    for (const auto &interval : intervals)
        maximumEnds.push_back(maximumEnds.empty() ? interval.second : std::max(maximumEnds.back(), interval.second));
    for (const auto &source : pattern.notes)
    {
        const auto note = document.FindNote(source.sourceOrder);
        const auto headId = note ? note->head.note.sourceOrder : source.sourceOrder;
        if (!visited.insert(headId).second)
            continue;
        const auto begin = note ? note->head.note.position : source.position;
        const auto end = note && note->tail ? note->tail->note.position : begin;
        const auto next = std::ranges::upper_bound(intervals, end, {}, &decltype(intervals)::value_type::first);
        const auto count = static_cast<std::size_t>(next - intervals.begin());
        const bool overlapsBlanks = includeBlanks && Intersects(begin, end, anchor, pasteEnd);
        const bool replaced = overlapsBlanks || (count != 0 && maximumEnds[count - 1] >= begin);
        if (replaced)
        {
            removed.insert(headId);
            if (note && note->tail)
                removed.insert(note->tail->note.sourceOrder);
        }
    }
    std::erase_if(pattern.notes, [&removed](const auto &note) { return removed.contains(note.sourceOrder); });
    pattern.notes.insert(pattern.notes.end(), added.begin(), added.end());
    // One replacement is one history action, including everything overwritten.
    return workspace.ReplaceNotes(std::move(pattern));
}

// Timing: the selected rows of the timing list.
class EditorWorkspace::TimingList final : public EditorWorkspace::ListKind
{
  public:
    Copied Copy(const EditorWorkspace &workspace) const override
    {
        CopiedSpan span;
        TimingClip clip;
        for (const auto row : workspace.timingRows_.rows)
        {
            const auto &event = workspace.Document().Timing().at(row);
            clip.timing.push_back({event, {}});
            span.Extend(event.position, event.position);
        }
        if (span.Empty())
            return {};
        const auto &timeline = workspace.Document().Timeline();
        for (auto &item : clip.timing)
            if (auto refused = span.Offset(timeline, item.value.position, item.offset))
                return std::move(*refused);
        Clipboard clipboard{{}, std::move(clip)};
        if (auto refused = span.Length(timeline, clipboard.length))
            return std::move(*refused);
        return clipboard;
    }
    bool Holds(const Clipboard &clipboard) const noexcept override
    {
        return std::holds_alternative<TimingClip>(clipboard.items);
    }
    std::optional<BlockRefusal> Paste(EditorWorkspace &workspace, const Clipboard &clipboard, MusicalPosition anchor,
                                      bool includeBlanks) const override
    {
        const auto &copied = std::get<TimingClip>(clipboard.items);
        const auto &timeline = workspace.Document().Timeline();
        auto timing = workspace.Document().Timing();
        MusicalPosition end;
        if (auto refused = Assign(end, timeline.TryAddWholeNotes(anchor, clipboard.length)))
            return std::move(*refused);
        std::set<std::pair<MusicalPosition, TimingDirectiveType>> replaced;
        std::vector<TimingDirective> added;
        for (const auto &item : copied.timing)
        {
            auto event = item.value;
            if (auto refused = Assign(event.position, timeline.TryAddWholeNotes(anchor, item.offset)))
                return std::move(*refused);
            if (event.type == TimingDirectiveType::MeasureLength && event.position.fraction != Rational{})
                return EditorMessage::Keyed("Editor.errors.measureLengthPasteStart");
            replaced.emplace(event.position, event.type);
            added.push_back(std::move(event));
        }
        std::erase_if(timing,
                      [&](const auto &event)
                      {
                          const bool inBlankRange = includeBlanks && event.position >= anchor && event.position <= end;
                          return inBlankRange || replaced.contains({event.position, event.type});
                      });
        timing.insert(timing.end(), added.begin(), added.end());
        return workspace.ReplaceTiming(std::move(timing));
    }
    bool HasSelection(const EditorWorkspace &workspace) const noexcept override
    {
        return !workspace.timingRows_.rows.empty();
    }
    std::optional<EditorMessage> Erase(EditorWorkspace &workspace) const override
    {
        const auto &selected = workspace.timingRows_.rows;
        auto timing = workspace.Document().Timing();
        std::size_t row = 0;
        std::erase_if(timing, [&selected, &row](const auto &) { return selected.contains(row++); });
        return workspace.ReplaceTiming(std::move(timing));
    }
    ListSelection EditorWorkspace::*Rows() const noexcept override { return &EditorWorkspace::timingRows_; }
    std::size_t RowCount(const IEditorDocument &document) const noexcept override { return document.Timing().size(); }
};

// Effects: the selected rows of the effect list, commands first and then hit sound changes.
class EditorWorkspace::EffectList final : public EditorWorkspace::ListKind
{
  public:
    Copied Copy(const EditorWorkspace &workspace) const override
    {
        CopiedSpan span;
        EffectClip clip;
        const auto &effects = workspace.Document().Effects();
        for (const auto row : workspace.effectRows_.rows)
        {
            if (row < effects.commands.size())
            {
                const auto &event = effects.commands[row];
                clip.commands.push_back({event, {}});
                span.Extend(event.position, event.endPosition.value_or(event.position));
            }
            else
            {
                const auto &event = effects.hitSoundChanges.at(row - effects.commands.size());
                clip.sounds.push_back({event, {}});
                span.Extend(event.position, event.position);
            }
        }
        if (span.Empty())
            return {};
        const auto &timeline = workspace.Document().Timeline();
        for (auto &item : clip.sounds)
            if (auto refused = span.Offset(timeline, item.value.position, item.offset))
                return std::move(*refused);
        for (auto &item : clip.commands)
        {
            if (auto refused = span.Offset(timeline, item.value.position, item.offset))
                return std::move(*refused);
            if (!item.value.endPosition)
                continue;
            Rational endOffset;
            if (auto refused = span.Offset(timeline, *item.value.endPosition, endOffset))
                return std::move(*refused);
            item.endOffset = endOffset;
        }
        Clipboard clipboard{{}, std::move(clip)};
        if (auto refused = span.Length(timeline, clipboard.length))
            return std::move(*refused);
        return clipboard;
    }
    bool Holds(const Clipboard &clipboard) const noexcept override
    {
        return std::holds_alternative<EffectClip>(clipboard.items);
    }
    std::optional<BlockRefusal> Paste(EditorWorkspace &workspace, const Clipboard &clipboard, MusicalPosition anchor,
                                      bool includeBlanks) const override;
    bool HasSelection(const EditorWorkspace &workspace) const noexcept override
    {
        return !workspace.effectRows_.rows.empty();
    }
    std::optional<EditorMessage> Erase(EditorWorkspace &workspace) const override
    {
        const auto &selected = workspace.effectRows_.rows;
        auto effects = workspace.Document().Effects();
        std::size_t row = 0;
        std::erase_if(effects.commands, [&selected, &row](const auto &) { return selected.contains(row++); });
        std::erase_if(effects.hitSoundChanges, [&selected, &row](const auto &) { return selected.contains(row++); });
        return workspace.ReplaceEffects(std::move(effects));
    }
    ListSelection EditorWorkspace::*Rows() const noexcept override { return &EditorWorkspace::effectRows_; }
    std::size_t RowCount(const IEditorDocument &document) const noexcept override
    {
        return document.Effects().commands.size() + document.Effects().hitSoundChanges.size();
    }
};

std::optional<EditorWorkspace::BlockRefusal> EditorWorkspace::EffectList::Paste(EditorWorkspace &workspace,
                                                                                const Clipboard &clipboard,
                                                                                MusicalPosition anchor,
                                                                                bool includeBlanks) const
{
    const auto &copied = std::get<EffectClip>(clipboard.items);
    const auto &timeline = workspace.Document().Timeline();
    auto effects = workspace.Document().Effects();
    MusicalPosition end;
    if (auto refused = Assign(end, timeline.TryAddWholeNotes(anchor, clipboard.length)))
        return std::move(*refused);
    using Index = IntervalIndex<MusicalPosition, bool>;
    using Track = std::pair<EffectCommandType, std::string>;
    std::map<Track, std::vector<Index::Entry>> intervals;
    std::map<Track, Index> indices;
    std::vector<EffectCommand> addedCommands;
    std::vector<HitSoundChange> addedSounds;
    std::set<std::pair<int, MusicalPosition>> replacedSounds;
    for (const auto &item : copied.commands)
    {
        auto event = item.value;
        if (auto refused = Assign(event.position, timeline.TryAddWholeNotes(anchor, item.offset)))
            return std::move(*refused);
        if (item.endOffset)
        {
            MusicalPosition endPosition;
            if (auto refused = Assign(endPosition, timeline.TryAddWholeNotes(anchor, *item.endOffset)))
                return std::move(*refused);
            event.endPosition = endPosition;
        }
        intervals[{event.Type(), std::string(EffectTarget(event))}].push_back(
            {event.position, event.endPosition.value_or(event.position), true});
        addedCommands.push_back(std::move(event));
    }
    for (const auto &item : copied.sounds)
    {
        auto event = item.value;
        if (auto refused = Assign(event.position, timeline.TryAddWholeNotes(anchor, item.offset)))
            return std::move(*refused);
        replacedSounds.emplace(event.keyType, event.position);
        addedSounds.push_back(std::move(event));
    }
    for (auto &[track, entries] : intervals)
        indices[track].Assign(std::move(entries));
    // Query copied intervals once per existing event instead of erasing the
    // whole list repeatedly for each copied effect.
    std::erase_if(effects.commands,
                  [&](const auto &event)
                  {
                      const auto finish = event.endPosition.value_or(event.position);
                      if (includeBlanks && Intersects(event.position, finish, anchor, end))
                          return true;
                      bool replaced = false;
                      if (const auto track = indices.find({event.Type(), std::string(EffectTarget(event))}); track != indices.end())
                          track->second.Visit(event.position, finish, [&](bool) { replaced = true; });
                      return replaced;
                  });
    std::erase_if(effects.hitSoundChanges,
                  [&](const auto &event)
                  {
                      const bool inBlankRange = includeBlanks && event.position >= anchor && event.position <= end;
                      return inBlankRange || replacedSounds.contains({event.keyType, event.position});
                  });
    effects.commands.insert(effects.commands.end(), addedCommands.begin(), addedCommands.end());
    effects.hitSoundChanges.insert(effects.hitSoundChanges.end(), addedSounds.begin(), addedSounds.end());
    return workspace.ReplaceEffects(std::move(effects));
}

const EditorWorkspace::NoteList EditorWorkspace::noteList_{};
const EditorWorkspace::TimingList EditorWorkspace::timingList_{};
const EditorWorkspace::EffectList EditorWorkspace::effectList_{};

const EditorWorkspace::ListKind &EditorWorkspace::CurrentList() const noexcept
{
    // In EditorFocus order.
    static constexpr std::array<const ListKind *, 3> lists{&noteList_, &timingList_, &effectList_};
    return *lists[static_cast<std::size_t>(Focus())];
}

#include "Note/Submodules/DrumRollInputRule.h"
#include "Note/Submodules/TickRollInputRule.h"
#include "Note/Submodules/TimedSequenceInputRule.h"
#include "Note/Submodules/HoldInputRule.h"
#include "TaikoBuildSupport.h"
#include "TaikoNoteKinds.h"
#include "TaikoSoundPolicy.h"

namespace
{
constexpr int DefaultLongNoteSubdivision = 12;

// A long note of the hit count option, or of one hit per default subdivision between head and tail.
[[nodiscard]] std::optional<TimedLongNote> ReadCountedNote(const CompiledPatternNote &head,
                                                           const CompiledPatternNote &tail,
                                                           const MusicalTimeline &timeline,
                                                           std::vector<Diagnostic> &diagnostics)
{
    const auto hitCount = ReadHitCount(
        head.note,
        std::max(std::size_t{1},
                 timeline.CountSubdivisions(head.note.position, tail.note.position, DefaultLongNoteSubdivision)),
        diagnostics);
    if (!hitCount)
        return std::nullopt;
    return TimedLongNote{.end = tail.timing, .hitCount = *hitCount};
}
// A long note with one tick per subdivision of the TickDivision option.
[[nodiscard]] std::optional<TimedLongNote> ReadTickedNote(const CompiledPatternNote &head,
                                                          const CompiledPatternNote &tail,
                                                          const MusicalTimeline &timeline,
                                                          std::vector<Diagnostic> &diagnostics)
{
    const auto division = ReadPositiveOption(head.note, TickDivision, 16, diagnostics);
    if (!division)
        return std::nullopt;
    return TimedLongNote{.end = tail.timing,
                         .tickTimes = timeline.CompileSubdivisions(head.note.position, tail.note.position, *division)};
}

// The preview reads the same options as play and hands a bad one's diagnostic to the cues' Reject.
[[nodiscard]] std::optional<std::size_t> PreviewTickDivision(const PatternNote &head, ITaikoPreviewCues &cues)
{
    std::vector<Diagnostic> diagnostics;
    const auto division = ReadPositiveOption(head, TickDivision, 16, diagnostics);
    if (!division)
        cues.Reject(diagnostics.front().message);
    return division;
}
[[nodiscard]] std::optional<TaikoAction> PreviewBuzzAction(const PatternNote &head, ITaikoPreviewCues &cues)
{
    std::vector<Diagnostic> diagnostics;
    const auto action = ReadBuzzAction(head, diagnostics);
    if (!action)
        cues.Reject(diagnostics.front().message);
    return action;
}

// The head cue, then one cue per body tick. A tick on the active head was already its cue.
void AppendTickedPreview(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                         const MusicalTimeline &timeline, const TaikoAction input, ITaikoPreviewCues &cues)
{
    cues.Append(head.note, input, head.timing, false);
    const auto division = PreviewTickDivision(head.note, cues);
    if (!division)
        return;
    const auto ticks = timeline.CompileSubdivisions(head.note.position, tail.note.position, *division);
    const std::size_t firstBodyTick = head.positionActive && !ticks.empty() && ticks.front() == head.timing ? 1 : 0;
    for (std::size_t i = firstBodyTick; i < ticks.size(); ++i)
        cues.Append(head.note, input, ticks[i], false);
}

// What every long type shares: a Down note of the type is a Kat tap, Mirror and Random leave it alone, and the
// result counts it in the roll group.
class LongNoteKind : public ITaikoNoteKind
{
  public:
    std::optional<TaikoAction> WrittenSide(const PatternNote &) const override { return std::nullopt; }
    // Roll, Balloon and DengDeng ask for a number of hits.
    std::optional<TimedLongNote> ReadLongNote(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                                              const MusicalTimeline &timeline,
                                              std::vector<Diagnostic> &diagnostics) const override
    {
        return ReadCountedNote(head, tail, timeline, diagnostics);
    }
    TaikoNoteParts MakeTapNote(const TimedNote &note, InternedNameTable &names) const override
    {
        return MakeKatTapNote(note, names);
    }
    std::optional<bool> KatSide(const TimedNote &) const override { return std::nullopt; }
    void SetKatSide(TimedNote &, bool) const override {}
    void AppendTapPreview(const PatternNote &note, const RhythmTime time, ITaikoPreviewCues &cues) const override
    {
        cues.Append(note, TaikoAction::Don, time, false);
    }
    // The head's cue only; a roll's free hits cannot be predicted.
    void AppendLongPreview(const CompiledPatternNote &head, const CompiledPatternNote &, const MusicalTimeline &,
                           ITaikoPreviewCues &cues) const override
    {
        cues.Append(head.note, TaikoAction::Don, head.timing, false);
    }
    // Roll, Balloon and DengDeng count the default hit count even when the option gives one (ReadCountedNote).
    bool TicksComputable(const PatternNote &head, const PatternNote &tail,
                         const MusicalTimeline &timeline) const override
    {
        return std::holds_alternative<std::size_t>(
            timeline.TryCountSubdivisions(head.position, tail.position, DefaultLongNoteSubdivision));
    }
    TaikoResultGroup ResultGroup() const noexcept override { return TaikoResultGroup::Roll; }
    bool CountsAcceptedTicks() const noexcept override { return false; }
};

// TickRoll and Buzz: the ticks of the TickDivision option. A bad option is reported by the build, which then makes no
// ticks, so it is not refused here.
[[nodiscard]] bool TickDivisionComputable(const PatternNote &head, const PatternNote &tail,
                                          const MusicalTimeline &timeline)
{
    std::vector<Diagnostic> ignored;
    const auto division = ReadPositiveOption(head, TickDivision, 16, ignored);
    return !division ||
           std::holds_alternative<std::vector<RhythmTime>>(
               timeline.TryCompileSubdivisions(head.position, tail.position, *division));
}

// Roll and big roll: a count of hits of either side.
class RollKind final : public LongNoteKind
{
  public:
    TaikoNoteParts MakeLongNote(const TimedNote &note, InternedNameTable &names) const override
    {
        return {std::make_unique<DrumRollInputRule>(
                    std::vector<NoteAction>{ActionValue(TaikoAction::Don), ActionValue(TaikoAction::Kat)},
                    note.longNote->end, note.longNote->hitCount),
                MakeTickSoundPolicy(names, note.hitSound)};
    }
};

// Tick roll and big tick roll: one tick per subdivision, either side.
class TickRollKind final : public LongNoteKind
{
  public:
    std::optional<TimedLongNote> ReadLongNote(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                                              const MusicalTimeline &timeline,
                                              std::vector<Diagnostic> &diagnostics) const override
    {
        return ReadTickedNote(head, tail, timeline, diagnostics);
    }
    TaikoNoteParts MakeLongNote(const TimedNote &note, InternedNameTable &names) const override
    {
        return {std::make_unique<TickRollInputRule>(
                    std::vector<NoteAction>{ActionValue(TaikoAction::Don), ActionValue(TaikoAction::Kat)},
                    note.longNote->end, note.longNote->tickTimes),
                MakeTickSoundPolicy(names, note.hitSound)};
    }
    // TickRoll's freely chosen input is represented by Don in the preview.
    void AppendLongPreview(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                           const MusicalTimeline &timeline, ITaikoPreviewCues &cues) const override
    {
        AppendTickedPreview(head, tail, timeline, TaikoAction::Don, cues);
    }
    bool TicksComputable(const PatternNote &head, const PatternNote &tail,
                         const MusicalTimeline &timeline) const override
    {
        return TickDivisionComputable(head, tail, timeline);
    }
    bool CountsAcceptedTicks() const noexcept override { return true; }
};

// Balloon: a count of Don hits, then a pop.
class BalloonKind final : public LongNoteKind
{
  public:
    TaikoNoteParts MakeLongNote(const TimedNote &note, InternedNameTable &names) const override
    {
        return {std::make_unique<TimedSequenceInputRule>(std::vector<NoteAction>{ActionValue(TaikoAction::Don)},
                                                         note.longNote->hitCount, note.longNote->end),
                MakeBalloonSoundPolicy(names, note.hitSound)};
    }
};

// DengDeng: a count of hits that alternate Don and Kat.
class DengDengKind final : public LongNoteKind
{
  public:
    TaikoNoteParts MakeLongNote(const TimedNote &note, InternedNameTable &names) const override
    {
        return {std::make_unique<TimedSequenceInputRule>(
                    std::vector<NoteAction>{ActionValue(TaikoAction::Don), ActionValue(TaikoAction::Kat)},
                    note.longNote->hitCount, note.longNote->end, true),
                MakeAlternatingSoundPolicy(names, note.hitSound)};
    }
};

// Buzz: a timed head of its Action side, then body ticks held on that side. Mirror and Random swap the side.
class BuzzKind final : public LongNoteKind
{
  public:
    std::optional<TaikoAction> WrittenSide(const PatternNote &note) const override
    {
        std::vector<Diagnostic> ignored;
        return ReadBuzzAction(note, ignored);
    }
    std::optional<TimedLongNote> ReadLongNote(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                                              const MusicalTimeline &timeline,
                                              std::vector<Diagnostic> &diagnostics) const override
    {
        const bool sided = ReadBuzzAction(head.note, diagnostics).has_value();
        auto held = ReadTickedNote(head, tail, timeline, diagnostics);
        if (!sided || !held)
            return std::nullopt;
        // The head has its own timing score, not a body tick.
        if (head.positionActive && !held->tickTimes.empty() && held->tickTimes.front() == head.timing)
            held->tickTimes.erase(held->tickTimes.begin());
        return held;
    }
    TaikoNoteParts MakeLongNote(const TimedNote &note, InternedNameTable &names) const override
    {
        const TaikoAction side = SideOf(note);
        const TaikoAction other = side == TaikoAction::Don ? TaikoAction::Kat : TaikoAction::Don;
        auto rule = std::make_unique<HoldInputRule>(ActionValue(side), note.longNote->end, note.longNote->tickTimes,
                                                    JudgementGrade::Good, ActionValue(other));
        const std::string buzzSound = NoteSound(note.hitSound, side);
        auto policy = std::make_unique<MappedNoteSoundPolicy>();
        policy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted, .cue = Cue(names, buzzSound)});
        policy->Bind(SoundBinding{.eventType = NoteEventType::TickAccepted, .cue = Cue(names, buzzSound, "TickSound")});
        return {std::move(rule), std::move(policy)};
    }
    bool TicksComputable(const PatternNote &head, const PatternNote &tail,
                         const MusicalTimeline &timeline) const override
    {
        return TickDivisionComputable(head, tail, timeline);
    }
    std::optional<bool> KatSide(const TimedNote &note) const override
    {
        if (!note.side)
            return std::nullopt;
        return SideOf(note) == TaikoAction::Kat;
    }
    void SetKatSide(TimedNote &note, const bool kat) const override
    {
        note.side = ActionValue(kat ? TaikoAction::Kat : TaikoAction::Don);
    }
    void AppendLongPreview(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                           const MusicalTimeline &timeline, ITaikoPreviewCues &cues) const override
    {
        if (const auto action = PreviewBuzzAction(head.note, cues))
            AppendTickedPreview(head, tail, timeline, *action, cues);
    }
    bool CountsAcceptedTicks() const noexcept override { return true; }
};
} // namespace

const ITaikoNoteKind &TaikoRollKind() noexcept
{
    static const RollKind kind;
    return kind;
}
const ITaikoNoteKind &TaikoTickRollKind() noexcept
{
    static const TickRollKind kind;
    return kind;
}
const ITaikoNoteKind &TaikoBalloonKind() noexcept
{
    static const BalloonKind kind;
    return kind;
}
const ITaikoNoteKind &TaikoDengDengKind() noexcept
{
    static const DengDengKind kind;
    return kind;
}
const ITaikoNoteKind &TaikoBuzzKind() noexcept
{
    static const BuzzKind kind;
    return kind;
}

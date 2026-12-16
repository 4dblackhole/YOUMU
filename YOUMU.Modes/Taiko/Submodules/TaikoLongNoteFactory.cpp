#include "Note/Submodules/RuleBasedNote.h"
#include "Note/Submodules/DrumRollInputRule.h"
#include "Note/Submodules/TickRollInputRule.h"
#include "Note/Submodules/TimedSequenceInputRule.h"
#include "Note/Submodules/HoldInputRule.h"
#include "TaikoBuildSupport.h"
#include "TaikoNoteKinds.h"
#include "TaikoSessionBuilder.h"
#include "TaikoSoundPolicy.h"

namespace
{
constexpr int DefaultLongNoteSubdivision = 12;

// The hit count option, or one per default subdivision between head and tail.
[[nodiscard]] std::optional<std::size_t> ReadLongNoteHitCount(const CompiledPatternNote &head,
                                                              const CompiledPatternNote &tail,
                                                              const MusicalTimeline &timeline,
                                                              std::vector<Diagnostic> &diagnostics)
{
    return ReadHitCount(
        head.note,
        std::max(std::size_t{1},
                 timeline.CountSubdivisions(head.note.position, tail.note.position, DefaultLongNoteSubdivision)),
        diagnostics);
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
    TaikoNoteParts MakeTapNote(const PatternNote &source, InternedNameTable &names) const override
    {
        return MakeKatTapNote(source, names);
    }
    std::optional<bool> KatSide(const PatternNote &) const override { return std::nullopt; }
    void SetKatSide(PatternNote &, bool) const override {}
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
    // Roll, Balloon and DengDeng count the default hit count even when the option gives one (ReadLongNoteHitCount).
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
    std::optional<TaikoLongNoteParts> MakeLongNote(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                                                   const MusicalTimeline &timeline,
                                                   std::vector<Diagnostic> &diagnostics,
                                                   InternedNameTable &names) const override
    {
        const auto hitCount = ReadLongNoteHitCount(head, tail, timeline, diagnostics);
        if (!hitCount.has_value())
            return std::nullopt;
        TaikoLongNoteParts parts;
        parts.note = {std::make_unique<DrumRollInputRule>(
                          std::vector<NoteAction>{ActionValue(TaikoAction::Don), ActionValue(TaikoAction::Kat)},
                          tail.timing, *hitCount),
                      MakeTickSoundPolicy(names, head.note.hitSound)};
        return parts;
    }
};

// Tick roll and big tick roll: one tick per subdivision, either side.
class TickRollKind final : public LongNoteKind
{
  public:
    std::optional<TaikoLongNoteParts> MakeLongNote(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                                                   const MusicalTimeline &timeline,
                                                   std::vector<Diagnostic> &diagnostics,
                                                   InternedNameTable &names) const override
    {
        const auto division = ReadPositiveOption(head.note, TickDivision, 16, diagnostics);
        if (!division)
            return std::nullopt;
        TaikoLongNoteParts parts;
        parts.tickTimes = timeline.CompileSubdivisions(head.note.position, tail.note.position, *division);
        parts.note = {std::make_unique<TickRollInputRule>(
                          std::vector<NoteAction>{ActionValue(TaikoAction::Don), ActionValue(TaikoAction::Kat)},
                          tail.timing, parts.tickTimes),
                      MakeTickSoundPolicy(names, head.note.hitSound)};
        return parts;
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
    std::optional<TaikoLongNoteParts> MakeLongNote(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                                                   const MusicalTimeline &timeline,
                                                   std::vector<Diagnostic> &diagnostics,
                                                   InternedNameTable &names) const override
    {
        const auto hitCount = ReadLongNoteHitCount(head, tail, timeline, diagnostics);
        if (!hitCount)
            return std::nullopt;
        TaikoLongNoteParts parts;
        parts.note = {std::make_unique<TimedSequenceInputRule>(std::vector<NoteAction>{ActionValue(TaikoAction::Don)},
                                                               *hitCount, tail.timing),
                      MakeBalloonSoundPolicy(names, head.note.hitSound)};
        return parts;
    }
};

// DengDeng: a count of hits that alternate Don and Kat.
class DengDengKind final : public LongNoteKind
{
  public:
    std::optional<TaikoLongNoteParts> MakeLongNote(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                                                   const MusicalTimeline &timeline,
                                                   std::vector<Diagnostic> &diagnostics,
                                                   InternedNameTable &names) const override
    {
        const auto hitCount = ReadLongNoteHitCount(head, tail, timeline, diagnostics);
        if (!hitCount)
            return std::nullopt;
        TaikoLongNoteParts parts;
        parts.note = {std::make_unique<TimedSequenceInputRule>(
                          std::vector<NoteAction>{ActionValue(TaikoAction::Don), ActionValue(TaikoAction::Kat)},
                          *hitCount, tail.timing, true),
                      MakeAlternatingSoundPolicy(names, head.note.hitSound)};
        return parts;
    }
};

// Buzz: a timed head of its Action side, then body ticks held on that side. Mirror and Random swap the side.
class BuzzKind final : public LongNoteKind
{
  public:
    std::optional<TaikoLongNoteParts> MakeLongNote(const CompiledPatternNote &head, const CompiledPatternNote &tail,
                                                   const MusicalTimeline &timeline,
                                                   std::vector<Diagnostic> &diagnostics,
                                                   InternedNameTable &names) const override
    {
        const std::optional<TaikoAction> buzzAction = ReadBuzzAction(head.note, diagnostics);
        const auto division = ReadPositiveOption(head.note, TickDivision, 16, diagnostics);
        if (!buzzAction.has_value() || !division.has_value())
            return std::nullopt;
        TaikoLongNoteParts parts;
        parts.buzzAction = buzzAction;
        parts.tickTimes = timeline.CompileSubdivisions(head.note.position, tail.note.position, *division);
        // The head has its own timing score, not a body tick.
        if (head.positionActive && !parts.tickTimes.empty() && parts.tickTimes.front() == head.timing)
            parts.tickTimes.erase(parts.tickTimes.begin());
        const TaikoAction other = *buzzAction == TaikoAction::Don ? TaikoAction::Kat : TaikoAction::Don;
        auto rule = std::make_unique<HoldInputRule>(ActionValue(*buzzAction), tail.timing, parts.tickTimes,
                                                    JudgementGrade::Good, ActionValue(other));
        const std::string buzzSound = NoteSound(head.note, *buzzAction);
        auto policy = std::make_unique<MappedNoteSoundPolicy>();
        policy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted, .cue = Cue(names, buzzSound)});
        policy->Bind(SoundBinding{.eventType = NoteEventType::TickAccepted, .cue = Cue(names, buzzSound, "TickSound")});
        parts.note = {std::move(rule), std::move(policy)};
        return parts;
    }
    bool TicksComputable(const PatternNote &head, const PatternNote &tail,
                         const MusicalTimeline &timeline) const override
    {
        return TickDivisionComputable(head, tail, timeline);
    }
    std::optional<bool> KatSide(const PatternNote &note) const override
    {
        const auto action = FindOption(note, Action);
        if (!action)
            return std::nullopt;
        if (EqualsInsensitive(*action, "Kat"))
            return true;
        if (EqualsInsensitive(*action, "Don"))
            return false;
        return std::nullopt;
    }
    void SetKatSide(PatternNote &note, const bool kat) const override
    {
        for (auto &field : note.extraData)
        {
            const auto equals = field.find('=');
            if (equals != std::string::npos &&
                EqualsInsensitive(Trim(std::string_view(field).substr(0, equals)), Action))
                field = kat ? "Action=Kat" : "Action=Don";
        }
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

void TaikoSessionBuilder::AddLongNote(const CompiledPatternNote &compiledHead,
                                      const CompiledPatternNote &compiledTail,
                                      const MusicalTimeline &timeline,
                                      const AccuracyRange &profile,
                                      Lane &lane, PlaySession &session, NoteId &nextId,
                                      std::vector<Diagnostic> &diagnostics)
{
    const PatternNote &head = compiledHead.note;
    const PatternNote &tail = compiledTail.note;
    const RhythmTime begin = compiledHead.timing;
    const RhythmTime end = compiledTail.timing;
    if (end < begin)
    {
        diagnostics.push_back({DiagnosticSeverity::Warning, tail.source,
                               "Ignored a long note whose compiled end precedes its start."});
        return;
    }

    // The kind translates the Taiko-specific options; the resulting rule
    // and sound policy remain backend-neutral rhythm objects.
    const TaikoNoteType type = static_cast<TaikoNoteType>(head.keyType);
    auto parts =
        TaikoNoteKindOf(head.keyType).MakeLongNote(compiledHead, compiledTail, timeline, diagnostics, session.Names());
    if (!parts.has_value())
    {
        return;
    }

    // One rule-based note owns the complete interval; presentation keeps
    // the tail time separate from its input and scoring rule.
    const NoteId noteId = nextId++;
    lane.AddNote(std::make_unique<RuleBasedNote>(noteId, begin, profile, std::move(parts->note.rule),
                                                 std::move(parts->note.soundPolicy)));
    session.SetNotePresentation(noteId,
                                {LongNoteVisualId(type, parts->buzzAction), end, std::move(parts->tickTimes)});
}

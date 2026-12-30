#include "TaikoNoteKinds.h"
#include "Contract/ContractFailure.h"
#include "Note/Submodules/CountedHitInputRule.h"
#include "Note/Submodules/SequenceInputRule.h"
#include "Note/Submodules/TapInputRule.h"
#include "TaikoBuildSupport.h"
#include "TaikoSoundPolicy.h"

namespace
{
// What every type with no long form shares. A YMP that writes one as a long note is refused when it is read.
class TapNoteKind : public ITaikoNoteKind
{
  public:
    std::optional<TaikoAction> WrittenSide(const PatternNote &) const override { return std::nullopt; }
    std::optional<TimedLongNote> ReadLongNote(const CompiledPatternNote &head, const CompiledPatternNote &,
                                              const MusicalTimeline &,
                                              std::vector<Diagnostic> &diagnostics) const override
    {
        diagnostics.push_back({DiagnosticSeverity::Error, head.note.source,
                               "The long-note key type is not supported by Taiko mode."});
        return std::nullopt;
    }
    TaikoNoteParts MakeLongNote(const TimedNote &, InternedNameTable &) const override
    {
        FailContract("A Taiko chart holds a long note of a type with no long form.");
    }
    bool TicksComputable(const PatternNote &, const PatternNote &, const MusicalTimeline &) const override
    {
        return true;
    }
    void AppendLongPreview(const CompiledPatternNote &head, const CompiledPatternNote &, const MusicalTimeline &,
                           ITaikoPreviewCues &cues) const override
    {
        cues.Append(head.note, TaikoAction::Don, head.timing, false);
    }
    bool CountsAcceptedTicks() const noexcept override { return false; }
};

// Don or Kat: one hit of its side.
class SmallNoteKind final : public TapNoteKind
{
  public:
    explicit constexpr SmallNoteKind(const TaikoAction side) noexcept : side_(side) {}
    TaikoNoteParts MakeTapNote(const TimedNote &note, InternedNameTable &names) const override
    {
        return {std::make_unique<TapInputRule>(ActionValue(side_)),
                MakeTapSoundPolicy(names, NoteSound(note.hitSound, side_))};
    }
    std::optional<bool> KatSide(const TimedNote &) const override { return side_ == TaikoAction::Kat; }
    void SetKatSide(TimedNote &note, const bool kat) const override
    {
        note.keyType = static_cast<int>(kat ? TaikoNoteType::Kat : TaikoNoteType::Don);
    }
    void AppendTapPreview(const PatternNote &note, const RhythmTime time, ITaikoPreviewCues &cues) const override
    {
        cues.Append(note, side_, time, false);
    }
    TaikoResultGroup ResultGroup() const noexcept override { return TaikoResultGroup::Normal; }

  private:
    TaikoAction side_;
};

// Big Don or big Kat: two hits of its side, GOOD or better, counted once. With max strokes 1 it plays as Don or Kat.
class BigNoteKind final : public TapNoteKind
{
  public:
    explicit constexpr BigNoteKind(const TaikoAction side) noexcept : side_(side) {}
    std::optional<TaikoNoteType> OneStrokeType() const noexcept override
    {
        return side_ == TaikoAction::Kat ? TaikoNoteType::Kat : TaikoNoteType::Don;
    }
    TaikoNoteParts MakeTapNote(const TimedNote &note, InternedNameTable &names) const override
    {
        return {std::make_unique<CountedHitInputRule>(ActionValue(side_), 2, JudgementGrade::Good),
                MakeBigSoundPolicy(names, NoteSound(note.hitSound, side_, true), NoteSound(note.hitSound, side_))};
    }
    std::optional<bool> KatSide(const TimedNote &) const override { return side_ == TaikoAction::Kat; }
    void SetKatSide(TimedNote &note, const bool kat) const override
    {
        note.keyType = static_cast<int>(kat ? TaikoNoteType::BigKat : TaikoNoteType::BigDon);
    }
    // Both hits at once, as play sounds them: the big note's sound, then the ordinary one.
    void AppendTapPreview(const PatternNote &note, const RhythmTime time, ITaikoPreviewCues &cues) const override
    {
        cues.Append(note, side_, time, true);
        cues.Append(note, side_, time, false);
    }
    TaikoResultGroup ResultGroup() const noexcept override { return TaikoResultGroup::Big; }

  private:
    TaikoAction side_;
};

// Purple: Don then Kat, GOOD or better, each hit with its own side's sound. A kind of big note in the result.
class PurpleNoteKind final : public TapNoteKind
{
  public:
    TaikoNoteParts MakeTapNote(const TimedNote &note, InternedNameTable &names) const override
    {
        auto policy = std::make_unique<MappedNoteSoundPolicy>();
        for (const TaikoAction inputAction : {TaikoAction::Don, TaikoAction::Kat})
        {
            policy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted,
                                      .cue = Cue(names, NoteSound(note.hitSound, inputAction)),
                                      .inputAction = ActionValue(inputAction)});
        }
        return {std::make_unique<SequenceInputRule>(
                    std::vector<NoteAction>{ActionValue(TaikoAction::Don), ActionValue(TaikoAction::Kat)},
                    JudgementGrade::Good, true),
                std::move(policy)};
    }
    std::optional<bool> KatSide(const TimedNote &) const override { return std::nullopt; }
    void SetKatSide(TimedNote &, bool) const override {}
    void AppendTapPreview(const PatternNote &note, const RhythmTime time, ITaikoPreviewCues &cues) const override
    {
        cues.Append(note, TaikoAction::Don, time, false);
        cues.Append(note, TaikoAction::Kat, time, false);
    }
    TaikoResultGroup ResultGroup() const noexcept override { return TaikoResultGroup::Big; }
};

// A type the definitions do not list: it plays as a Kat tap, is previewed as Don and counts as big.
class UnknownNoteKind final : public TapNoteKind
{
  public:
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
    TaikoResultGroup ResultGroup() const noexcept override { return TaikoResultGroup::Big; }
};
} // namespace

TaikoNoteParts MakeKatTapNote(const TimedNote &note, InternedNameTable &names)
{
    return {std::make_unique<TapInputRule>(ActionValue(TaikoAction::Kat)),
            MakeTapSoundPolicy(names, NoteSound(note.hitSound, TaikoAction::Kat))};
}

const ITaikoNoteKind &TaikoDonKind() noexcept
{
    static const SmallNoteKind kind(TaikoAction::Don);
    return kind;
}
const ITaikoNoteKind &TaikoKatKind() noexcept
{
    static const SmallNoteKind kind(TaikoAction::Kat);
    return kind;
}
const ITaikoNoteKind &TaikoBigDonKind() noexcept
{
    static const BigNoteKind kind(TaikoAction::Don);
    return kind;
}
const ITaikoNoteKind &TaikoBigKatKind() noexcept
{
    static const BigNoteKind kind(TaikoAction::Kat);
    return kind;
}
const ITaikoNoteKind &TaikoPurpleKind() noexcept
{
    static const PurpleNoteKind kind;
    return kind;
}

const ITaikoNoteKind &TaikoNoteKindOf(const int persistedType) noexcept
{
    static const UnknownNoteKind unknown;
    const TaikoNoteDefinition *definition = FindTaikoNote(persistedType);
    return definition == nullptr ? unknown : definition->kind();
}

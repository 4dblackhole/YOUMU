#include "TaikoNoteKinds.h"
#include "Note/Submodules/CountedHitInputRule.h"
#include "Note/Submodules/SequenceInputRule.h"
#include "Note/Submodules/TapInputRule.h"
#include "TaikoBuildSupport.h"
#include "TaikoSoundPolicy.h"

namespace
{
// Don or Kat: one hit of its side.
class SmallNoteKind final : public ITaikoNoteKind
{
  public:
    explicit constexpr SmallNoteKind(const TaikoAction side) noexcept : side_(side) {}
    TaikoNoteParts MakeTapNote(const PatternNote &source, InternedNameTable &names) const override
    {
        return {std::make_unique<TapInputRule>(ActionValue(side_)),
                MakeTapSoundPolicy(names, NoteSound(source, side_))};
    }
    std::optional<TaikoLongNoteParts> MakeLongNote(const CompiledPatternNote &head, const CompiledPatternNote &,
                                                   const MusicalTimeline &, std::vector<Diagnostic> &diagnostics,
                                                   InternedNameTable &) const override
    {
        return RejectLongNote(head.note, diagnostics);
    }
    bool TicksComputable(const PatternNote &, const PatternNote &, const MusicalTimeline &) const override
    {
        return true;
    }
    std::optional<bool> KatSide(const PatternNote &) const override { return side_ == TaikoAction::Kat; }
    void SetKatSide(PatternNote &note, const bool kat) const override
    {
        note.keyType = static_cast<int>(kat ? TaikoNoteType::Kat : TaikoNoteType::Don);
    }
    void AppendTapPreview(const PatternNote &note, const RhythmTime time, ITaikoPreviewCues &cues) const override
    {
        cues.Append(note, side_, time, false);
    }
    void AppendLongPreview(const CompiledPatternNote &head, const CompiledPatternNote &, const MusicalTimeline &,
                           ITaikoPreviewCues &cues) const override
    {
        cues.Append(head.note, TaikoAction::Don, head.timing, false);
    }
    TaikoResultGroup ResultGroup() const noexcept override { return TaikoResultGroup::Normal; }
    bool CountsAcceptedTicks() const noexcept override { return false; }

  private:
    TaikoAction side_;
};

// Big Don or big Kat: two hits of its side, GOOD or better, counted once.
class BigNoteKind final : public ITaikoNoteKind
{
  public:
    explicit constexpr BigNoteKind(const TaikoAction side) noexcept : side_(side) {}
    TaikoNoteParts MakeTapNote(const PatternNote &source, InternedNameTable &names) const override
    {
        return {std::make_unique<CountedHitInputRule>(ActionValue(side_), 2, JudgementGrade::Good),
                MakeBigSoundPolicy(names, NoteSound(source, side_, true), NoteSound(source, side_))};
    }
    std::optional<TaikoLongNoteParts> MakeLongNote(const CompiledPatternNote &head, const CompiledPatternNote &,
                                                   const MusicalTimeline &, std::vector<Diagnostic> &diagnostics,
                                                   InternedNameTable &) const override
    {
        return RejectLongNote(head.note, diagnostics);
    }
    bool TicksComputable(const PatternNote &, const PatternNote &, const MusicalTimeline &) const override
    {
        return true;
    }
    std::optional<bool> KatSide(const PatternNote &) const override { return side_ == TaikoAction::Kat; }
    void SetKatSide(PatternNote &note, const bool kat) const override
    {
        note.keyType = static_cast<int>(kat ? TaikoNoteType::BigKat : TaikoNoteType::BigDon);
    }
    // Both hits at once, as play sounds them: the big note's sound, then the ordinary one.
    void AppendTapPreview(const PatternNote &note, const RhythmTime time, ITaikoPreviewCues &cues) const override
    {
        cues.Append(note, side_, time, true);
        cues.Append(note, side_, time, false);
    }
    void AppendLongPreview(const CompiledPatternNote &head, const CompiledPatternNote &, const MusicalTimeline &,
                           ITaikoPreviewCues &cues) const override
    {
        cues.Append(head.note, TaikoAction::Don, head.timing, false);
    }
    TaikoResultGroup ResultGroup() const noexcept override { return TaikoResultGroup::Big; }
    bool CountsAcceptedTicks() const noexcept override { return false; }

  private:
    TaikoAction side_;
};

// Purple: Don then Kat, GOOD or better, each hit with its own side's sound. A kind of big note in the result.
class PurpleNoteKind final : public ITaikoNoteKind
{
  public:
    TaikoNoteParts MakeTapNote(const PatternNote &source, InternedNameTable &names) const override
    {
        auto policy = std::make_unique<MappedNoteSoundPolicy>();
        for (const TaikoAction inputAction : {TaikoAction::Don, TaikoAction::Kat})
        {
            policy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted,
                                      .cue = Cue(names, NoteSound(source, inputAction)),
                                      .inputAction = ActionValue(inputAction)});
        }
        return {std::make_unique<SequenceInputRule>(
                    std::vector<NoteAction>{ActionValue(TaikoAction::Don), ActionValue(TaikoAction::Kat)},
                    JudgementGrade::Good, true),
                std::move(policy)};
    }
    std::optional<TaikoLongNoteParts> MakeLongNote(const CompiledPatternNote &head, const CompiledPatternNote &,
                                                   const MusicalTimeline &, std::vector<Diagnostic> &diagnostics,
                                                   InternedNameTable &) const override
    {
        return RejectLongNote(head.note, diagnostics);
    }
    bool TicksComputable(const PatternNote &, const PatternNote &, const MusicalTimeline &) const override
    {
        return true;
    }
    std::optional<bool> KatSide(const PatternNote &) const override { return std::nullopt; }
    void SetKatSide(PatternNote &, bool) const override {}
    void AppendTapPreview(const PatternNote &note, const RhythmTime time, ITaikoPreviewCues &cues) const override
    {
        cues.Append(note, TaikoAction::Don, time, false);
        cues.Append(note, TaikoAction::Kat, time, false);
    }
    void AppendLongPreview(const CompiledPatternNote &head, const CompiledPatternNote &, const MusicalTimeline &,
                           ITaikoPreviewCues &cues) const override
    {
        cues.Append(head.note, TaikoAction::Don, head.timing, false);
    }
    TaikoResultGroup ResultGroup() const noexcept override { return TaikoResultGroup::Big; }
    bool CountsAcceptedTicks() const noexcept override { return false; }
};

// A type the definitions do not list: it plays as a Kat tap, is previewed as Don and counts as big.
class UnknownNoteKind final : public ITaikoNoteKind
{
  public:
    TaikoNoteParts MakeTapNote(const PatternNote &source, InternedNameTable &names) const override
    {
        return MakeKatTapNote(source, names);
    }
    std::optional<TaikoLongNoteParts> MakeLongNote(const CompiledPatternNote &head, const CompiledPatternNote &,
                                                   const MusicalTimeline &, std::vector<Diagnostic> &diagnostics,
                                                   InternedNameTable &) const override
    {
        return RejectLongNote(head.note, diagnostics);
    }
    bool TicksComputable(const PatternNote &, const PatternNote &, const MusicalTimeline &) const override
    {
        return true;
    }
    std::optional<bool> KatSide(const PatternNote &) const override { return std::nullopt; }
    void SetKatSide(PatternNote &, bool) const override {}
    void AppendTapPreview(const PatternNote &note, const RhythmTime time, ITaikoPreviewCues &cues) const override
    {
        cues.Append(note, TaikoAction::Don, time, false);
    }
    void AppendLongPreview(const CompiledPatternNote &head, const CompiledPatternNote &, const MusicalTimeline &,
                           ITaikoPreviewCues &cues) const override
    {
        cues.Append(head.note, TaikoAction::Don, head.timing, false);
    }
    TaikoResultGroup ResultGroup() const noexcept override { return TaikoResultGroup::Big; }
    bool CountsAcceptedTicks() const noexcept override { return false; }
};
} // namespace

TaikoNoteParts MakeKatTapNote(const PatternNote &source, InternedNameTable &names)
{
    return {std::make_unique<TapInputRule>(ActionValue(TaikoAction::Kat)),
            MakeTapSoundPolicy(names, NoteSound(source, TaikoAction::Kat))};
}

std::optional<TaikoLongNoteParts> RejectLongNote(const PatternNote &head, std::vector<Diagnostic> &diagnostics)
{
    diagnostics.push_back(
        {DiagnosticSeverity::Error, head.source, "The long-note key type is not supported by Taiko mode."});
    return std::nullopt;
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

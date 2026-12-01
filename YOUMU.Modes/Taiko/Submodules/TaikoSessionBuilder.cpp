#include "TaikoSessionBuilder.h"
#include "Automation/EffectValidation.h"
#include "Mode/Submodules/PlaySessionTypes.h"
#include "Note/Submodules/CountedHitInputRule.h"
#include "Note/Submodules/RuleBasedNote.h"
#include "Note/Submodules/SequenceInputRule.h"
#include "Note/Submodules/TapInputRule.h"
#include "Parsing/LoadCancellation.h"
#include "Taiko/Results/TaikoResultCollector.h"
#include "Taiko/TaikoModeOptions.h"
#include "TaikoBuildSupport.h"
#include "TaikoChartNotes.h"
#include "TaikoNoteTransform.h"

namespace
{
    // The lines, or the Error of a NoteSpeed curve with no value at a measure start (EffectLookup::Value).
    std::variant<std::vector<MeasureLinePresentationInfo>, Diagnostic> BuildMeasureLines(
        const MusicalTimeline &timeline, const EffectLookup &effects)
    {
        std::vector<MeasureLinePresentationInfo> result;
        result.reserve(timeline.MeasureSpans().size());
        for (const auto &span : timeline.MeasureSpans())
        {
            if (span.end <= span.begin)
                continue;
            auto speed = effects.Value(EffectCommandType::NoteSpeed, span.begin);
            if (auto *error = std::get_if<Diagnostic>(&speed))
                return std::move(*error);
            result.push_back({span.begin, std::get<double>(speed)});
        }
        return result;
    }
} // namespace

ModeLoadResult TaikoSessionBuilder::CreateSession(const PatternDocument &pattern,
                                                  const EffectDocument &effects,
                                                  const PlaySessionOptions &options, ModeInputLayout inputLayout,
                                                  std::stop_token stop)
{
    // A cancelled build stops at a stage boundary below (Parsing/LoadCancellation.h) and returns no session.
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    ModeLoadResult result;
    if (pattern.mode != "Taiko")
    {
        result.diagnostics.push_back({DiagnosticSeverity::Error, {pattern.sourcePath, 1, 1},
                                      "Taiko charts must explicitly specify Mode: Taiko."});
        return result;
    }
    options.play.Validate();
    const auto judgeLevel = options.play.judgeLevel.value_or(pattern.judgementLevel);
    TaikoNoteTransform transform(options.play);
    auto session = std::make_unique<PlaySession>();
    session->SetHpLevel(pattern.hpLevel);
    session->SetPlayOptions(options.play, pattern.baseBpm);
    Lane &lane = session->Gear().CreateLane();
    const AccuracyRange &defaultRange = session->AddAccuracyRange(AccuracyRange("Taiko.Default", judgeLevel));
    const AccuracyRange &syncopationRange = session->AddAccuracyRange(AccuracyRange("Taiko.Syncopation", judgeLevel,
        AccuracyRange::DefaultLevel50Bands(), RhythmDuration{10'000}));

    MusicalTimeline timeline(pattern, options.globalOffset);
    ValidateEffectPositions(effects, timeline);
    auto compiledEffects = timeline.CompileEffects(effects);
    if (options.play.ignoreScrollEffects)
        std::erase_if(compiledEffects, [](const auto &effect) {
            return effect.command.type == EffectCommandType::NoteSpeed || effect.command.type == EffectCommandType::ScrollSpeed;
        });
    const EffectLookup effectLookup(compiledEffects);
    auto compiled = PlayableInSourceOrder(timeline.CompileNotes(pattern));
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    auto collector = MakeCollector(pattern, options, judgeLevel, *session, compiled.size());
    ConfigureHitSounds(*session, pattern, effects, timeline, result.diagnostics);
    if (!result.diagnostics.empty())
        return result;
    if (!ApplyNoteEffects(compiled, effects, effectLookup, result.diagnostics))
        return result;

    NoteBuild build{*session, lane, *collector, transform, timeline, effectLookup,
                    defaultRange, syncopationRange, result.diagnostics};
    for (const CompiledPatternNote &compiledNote : compiled)
    {
        const PatternNote &source = compiledNote.note;
        const TaikoPatternAction action = static_cast<TaikoPatternAction>(source.actionType);
        if (action == TaikoPatternAction::LongNoteStart)
            OpenLongNote(compiledNote, build);
        else if (action == TaikoPatternAction::LongNoteEnd)
            PairLongNote(compiledNote, build);
        else if (action != TaikoPatternAction::Down)
            build.diagnostics.push_back({DiagnosticSeverity::Warning, source.source,
                "Ignored unsupported Taiko note action."});
        // Match the original RPG Lane transaction: while a long-note
        // head is waiting for its tail, ordinary Down events in that same
        // lane do not create a second focus target inside the roll.
        else if (build.longNoteHead.has_value())
            build.diagnostics.push_back({DiagnosticSeverity::Warning, source.source,
                "Ignored ordinary note inside an active long note."});
        else
            AddTapNote(compiledNote, build);
    }

    if (build.longNoteHead)
        result.diagnostics.push_back({DiagnosticSeverity::Warning, build.longNoteHead->note.source,
            "Ignored long-note head without a matching end."});
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();

    ConfigureInput(*session, *collector, std::move(inputLayout), options.play);
    auto measureLines = BuildMeasureLines(timeline, effectLookup);
    if (auto *error = std::get_if<Diagnostic>(&measureLines))
    {
        result.diagnostics.push_back(std::move(*error));
        return result;
    }
    session->SetMeasureLines(std::get<std::vector<MeasureLinePresentationInfo>>(std::move(measureLines)));
    session->SetEffects(std::move(compiledEffects));
    if (options.play.metronome && !timeline.MeasureSpans().empty())
        session->metronomeBeats = CompileQuarterBeats(timeline,
            static_cast<std::int64_t>(timeline.MeasureSpans().size()) - 1, timeline.MeasureSpans().back().end);
    session->SetTimeline(std::move(timeline));
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    session->Gear().Finalize();
    session->SetResultCollector(std::move(collector));
    result.session = std::move(session);
    return result;
}

const AccuracyRange &TaikoSessionBuilder::NoteBuild::RangeAt(const MusicalPosition position) const
{
    return UsesSyncopation(effects, timeline, position) ? syncopationRange : defaultRange;
}

std::unique_ptr<TaikoResultCollector> TaikoSessionBuilder::MakeCollector(const PatternDocument &pattern,
                                                                         const PlaySessionOptions &options,
                                                                         const JudgeLevel judgeLevel,
                                                                         const PlaySession &session,
                                                                         const std::size_t noteCount)
{
    PlayResultSummary summary;
    summary.patternPath = pattern.sourcePath;
    summary.globalOffset = options.globalOffset;
    summary.patternName = pattern.name;
    summary.judgementLevel = judgeLevel;
    // The session's options, with Accelerate already resolved to this chart's multiplier.
    summary.playOptions = session.Options();
    return std::make_unique<TaikoResultCollector>(std::move(summary), noteCount);
}

bool TaikoSessionBuilder::ApplyNoteEffects(std::vector<CompiledPatternNote> &compiled, const EffectDocument &effects,
                                            const EffectLookup &effectLookup, std::vector<Diagnostic> &diagnostics)
{
    for (auto &note : compiled)
    {
        if (!note.note.hitSound.empty() && !effects.hitSounds.contains(note.note.hitSound))
        {
            diagnostics.push_back({DiagnosticSeverity::Error, note.note.source,
                "Note references an undefined YME hit sound index."});
            return false;
        }
        auto speed = effectLookup.Value(EffectCommandType::NoteSpeed, note.timing);
        if (auto *error = std::get_if<Diagnostic>(&speed))
        {
            diagnostics.push_back(std::move(*error));
            return false;
        }
        note.scrollMultiplier = std::get<double>(speed);
        // Explicit per-note assignments take precedence over timed defaults.
        if (effects.hitSounds.contains(note.note.hitSound))
        {
            note.note.hitSound = ChartSoundId(note.note.hitSound);
        }
    }
    return true;
}

// The Taiko Lane treats a long note as one active head/tail
// transaction per lane. Keeping that rule prevents a stray second
// LNStart from replacing the real head before its matching tail.
void TaikoSessionBuilder::OpenLongNote(const CompiledPatternNote &head, NoteBuild &build)
{
    if (!build.longNoteHead.has_value())
        build.longNoteHead = head;
    else
        build.diagnostics.push_back({DiagnosticSeverity::Warning, head.note.source,
            "Ignored overlapping long-note start; the active long note keeps its original head."});
}

void TaikoSessionBuilder::PairLongNote(const CompiledPatternNote &tail, NoteBuild &build)
{
    auto &head = build.longNoteHead;
    if (!head.has_value() || head->note.keyType != tail.note.keyType)
    {
        build.diagnostics.push_back({DiagnosticSeverity::Warning, tail.note.source,
            "Ignored long-note end without a matching active head."});
        return;
    }
    const auto longNoteId = build.nextId;
    build.transform.Apply(head->note);
    AddLongNote(*head, tail, build.timeline, build.RangeAt(head->note.position), build.lane, build.session,
                build.nextId, build.diagnostics);
    if (build.nextId > longNoteId)
    {
        build.session.SetNoteScrollMultiplier(longNoteId, head->scrollMultiplier);
        build.collector.RegisterNote(longNoteId, static_cast<TaikoNoteType>(head->note.keyType), head->timing);
    }
    head.reset();
}

void TaikoSessionBuilder::AddTapNote(const CompiledPatternNote &compiledNote, NoteBuild &build)
{
    PatternNote source = compiledNote.note;
    const AccuracyRange &profile = build.RangeAt(source.position);
    build.transform.Apply(source);
    const TaikoNoteType type = static_cast<TaikoNoteType>(source.keyType);
    const bool don = IsDonType(type);
    const NoteAction requiredAction = ActionValue(don ? TaikoAction::Don : TaikoAction::Kat);
    const bool big = type == TaikoNoteType::BigDon || type == TaikoNoteType::BigKat;
    std::unique_ptr<INoteRule> rule =
        big ? std::unique_ptr<INoteRule>(std::make_unique<CountedHitInputRule>(
                  requiredAction, 2, JudgementGrade::Good))
            : std::unique_ptr<INoteRule>(std::make_unique<TapInputRule>(requiredAction));
    if (type == TaikoNoteType::Purple)
    {
        rule = std::make_unique<SequenceInputRule>(
            std::vector<NoteAction>{ActionValue(TaikoAction::Don), ActionValue(TaikoAction::Kat)},
            JudgementGrade::Good, true);
    }
    std::string soundId = NoteSound(source, don ? TaikoAction::Don : TaikoAction::Kat, big);
    const NoteId noteId = build.nextId++;
    std::unique_ptr<const INoteSoundPolicy> soundPolicy =
        big ? MakeBigSoundPolicy(std::move(soundId)) : MakeTapSoundPolicy(std::move(soundId));
    if (type == TaikoNoteType::Purple)
    {
        auto purplePolicy = std::make_unique<MappedNoteSoundPolicy>();
        for (const TaikoAction inputAction : {TaikoAction::Don, TaikoAction::Kat})
        {
            purplePolicy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted,
                                                    .cue = Cue(NoteSound(source, inputAction)),
                                                    .inputAction = ActionValue(inputAction)});
        }
        soundPolicy = std::move(purplePolicy);
    }
    build.lane.AddNote(std::make_unique<RuleBasedNote>(noteId, compiledNote.timing, profile, std::move(rule),
                                                       std::move(soundPolicy)));
    build.session.SetNotePresentation(noteId, {TapVisualId(type), {}, false});
    build.session.SetNoteScrollMultiplier(noteId, compiledNote.scrollMultiplier);
    build.collector.RegisterNote(noteId, type, compiledNote.timing);
}

void TaikoSessionBuilder::ConfigureInput(PlaySession &session, TaikoResultCollector &collector,
                                         ModeInputLayout inputLayout, const PlayOptions &play)
{
    // Max strokes: only each column's first assigned keys play; the key overlay follows the same layout.
    inputLayout = LimitKeysPerBinding(std::move(inputLayout), static_cast<std::size_t>(TaikoMaxStrokes(play)));
    std::map<PhysicalKey, NoteAction> inputMapping;
    for (const auto &binding : inputLayout.bindings)
        for (const auto key : binding.keys)
            if (key != 0) inputMapping.emplace(key, binding.action);
    session.SetInputLayout(std::move(inputLayout));
    session.SetInputMapping(inputMapping);
    collector.SetInputMapping(std::move(inputMapping));
    session.SetFreeInputCue(ActionValue(TaikoAction::Don),
                            Cue(DonFreeInput, "UserInputFeedback"));
    session.SetFreeInputCue(ActionValue(TaikoAction::Kat),
                            Cue(KatFreeInput, "UserInputFeedback"));
}

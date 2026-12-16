#include "TaikoSessionBuilder.h"
#include "Automation/EffectValidation.h"
#include "Mode/Submodules/PlaySessionTypes.h"
#include "Note/Submodules/RuleBasedNote.h"
#include "Parsing/LoadCancellation.h"
#include "Taiko/Results/TaikoResultCollector.h"
#include "Taiko/TaikoModeOptions.h"
#include "TaikoBuildSupport.h"
#include "TaikoChartNotes.h"
#include "TaikoNoteKinds.h"
#include "TaikoNoteTransform.h"
#include <cmath>
#include <string>
#include <string_view>
#include <variant>

namespace
{
    // The NoteSpeed the play scrolls by at `time`, or the Error of a curve with no value there (EffectLookup::Value)
    // or with a value that cannot scroll (not positive and finite), reported at `where`.
    std::variant<double, Diagnostic> ScrollSpeedAt(const EffectLookup &effects, const RhythmTime time,
                                                   const SourceLocation &where, const std::string_view what)
    {
        auto speed = effects.Value(EffectCommandType::NoteSpeed, time);
        if (std::holds_alternative<Diagnostic>(speed))
            return speed;
        const double value = std::get<double>(speed);
        if (!std::isfinite(value) || value <= 0)
            return Diagnostic{DiagnosticSeverity::Error, where, std::string(what) + " must be positive and finite."};
        return value;
    }

    // The lines, or the Error of a NoteSpeed curve that cannot scroll a measure start (ScrollSpeedAt).
    std::variant<std::vector<MeasureLinePresentationInfo>, Diagnostic> BuildMeasureLines(
        const MusicalTimeline &timeline, const EffectLookup &effects, const SourceLocation &chart)
    {
        std::vector<MeasureLinePresentationInfo> result;
        result.reserve(timeline.MeasureSpans().size());
        for (const auto &span : timeline.MeasureSpans())
        {
            if (span.end <= span.begin)
                continue;
            auto speed = ScrollSpeedAt(effects, span.begin, chart, "Measure-line scroll multiplier");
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
    // A scroll speed in BPM on a chart whose base BPM leaves no scroll multiplier is that chart's load error.
    if (const auto refused = session->SetPlayOptions(options.play, pattern.baseBpm))
    {
        result.diagnostics.push_back({DiagnosticSeverity::Error, {pattern.sourcePath, 1, 1}, std::string(*refused)});
        return result;
    }
    Lane &lane = session->Gear().CreateLane();
    const AccuracyRange &defaultRange = session->AddAccuracyRange(AccuracyRange("Taiko.Default", judgeLevel));
    const AccuracyRange &syncopationRange = session->AddAccuracyRange(AccuracyRange("Taiko.Syncopation", judgeLevel,
        AccuracyRange::DefaultLevel50Bands(), RhythmDuration{10'000}));

    // A problem with the whole effect file stops the load alone, at the chart's first line, as TaikoMode reports
    // its own checks.
    const auto failed = [&pattern](const EditError &error) {
        ModeLoadResult failure;
        failure.diagnostics.push_back({DiagnosticSeverity::Error, {pattern.sourcePath, 1, 1}, error.message});
        return failure;
    };
    auto built = MusicalTimeline::TryCreate(pattern, options.globalOffset);
    if (const auto *rejection = std::get_if<TimelineRejection>(&built))
        return failed(rejection->error);
    auto &timeline = std::get<MusicalTimeline>(built);
    if (const auto error = CheckEffectPositions(effects, timeline))
        return failed(*error);
    auto compiledEffects = timeline.CompileEffects(effects);
    if (options.play.ignoreScrollEffects)
        std::erase_if(compiledEffects, [](const auto &effect) {
            return effect.command.Type() == EffectCommandType::NoteSpeed || effect.command.Type() == EffectCommandType::ScrollSpeed;
        });
    const EffectLookup effectLookup(compiledEffects);
    auto chart = ResolveTaikoNotes(timeline.CompileNotes(pattern), timeline);
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    auto collector = MakeCollector(pattern, options, judgeLevel, *session, chart.notes.size());
    ConfigureHitSounds(*session, pattern, effects, timeline, result.diagnostics);
    if (!result.diagnostics.empty())
        return result;
    if (!ApplyNoteEffects(chart.notes, effects, effectLookup, result.diagnostics))
        return result;

    NoteBuild build{*session, lane, *collector, transform, timeline, effectLookup,
                    defaultRange, syncopationRange, result.diagnostics};
    for (std::size_t index = 0; index < chart.notes.size(); ++index)
    {
        const CompiledPatternNote &compiledNote = chart.notes[index];
        const PatternNote &source = compiledNote.note;
        const TaikoPatternAction action = static_cast<TaikoPatternAction>(source.actionType);
        if (action == TaikoPatternAction::LongNoteStart)
            ReportOverlappedHead(index, chart, build);
        else if (action == TaikoPatternAction::LongNoteEnd)
            PairLongNote(index, chart, build);
        else if (action != TaikoPatternAction::Down)
            build.diagnostics.push_back({DiagnosticSeverity::Warning, source.source,
                "Ignored unsupported Taiko note action."});
        // Match the original RPG Lane transaction: while a long-note
        // head is waiting for its tail, ordinary Down events in that same
        // lane do not create a second focus target inside the roll.
        else if (chart.places[index] == LongNotePlace::Inside)
            build.diagnostics.push_back({DiagnosticSeverity::Warning, source.source,
                "Ignored ordinary note inside an active long note."});
        else
        {
            if (chart.places[index] == LongNotePlace::AtEnd)
                build.diagnostics.push_back({DiagnosticSeverity::Warning, source.source,
                    "Ordinary note at the same time as the end of a long note."});
            AddTapNote(compiledNote, build);
        }
    }

    for (std::size_t index = 0; index < chart.notes.size(); ++index)
        if (IsUnendedHead(chart, index))
            result.diagnostics.push_back({DiagnosticSeverity::Warning, chart.notes[index].note.source,
                "Ignored long-note head without a matching end."});
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();

    if (auto refused = ConfigureInput(*session, std::move(inputLayout), options.play))
    {
        result.diagnostics.push_back({DiagnosticSeverity::Error, {pattern.sourcePath, 1, 1}, std::move(*refused)});
        return result;
    }
    auto measureLines = BuildMeasureLines(timeline, effectLookup, {pattern.sourcePath, 1, 1});
    if (auto *error = std::get_if<Diagnostic>(&measureLines))
    {
        result.diagnostics.push_back(std::move(*error));
        return result;
    }
    session->SetMeasureLines(std::get<std::vector<MeasureLinePresentationInfo>>(std::move(measureLines)));
    if (const auto error = session->SetEffects(std::move(compiledEffects)))
        return failed(*error);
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
        auto speed = ScrollSpeedAt(effectLookup, note.timing, note.note.source, "Note scroll multiplier");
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

bool TaikoSessionBuilder::IsUnendedHead(const TaikoResolvedNotes &chart, const std::size_t index)
{
    const bool head = chart.notes[index].note.actionType == static_cast<int>(TaikoPatternAction::LongNoteStart);
    return head && chart.roles[index].fate == LongNoteFate::Unmatched;
}

// The Taiko Lane treats a long note as one active head/tail transaction, so long notes never overlap in the lane
// (GAME-06): the long-note rule keeps the earliest and removes a later one that starts at or before its end.
// A Played head waits for its tail; a head no tail closes is reported after the loop.
void TaikoSessionBuilder::ReportOverlappedHead(const std::size_t index, const TaikoResolvedNotes &chart,
                                               NoteBuild &build)
{
    const auto &role = chart.roles[index];
    const auto &source = chart.notes[index].note.source;
    if (role.fate == LongNoteFate::Overlapped)
        build.diagnostics.push_back({DiagnosticSeverity::Warning, source,
            RemovedLongNoteMessage(chart, role, "starts at or before the end of an earlier long note in the lane")});
    else if (role.fate == LongNoteFate::Uncomputable)
        build.diagnostics.push_back({DiagnosticSeverity::Warning, source,
            RemovedLongNoteMessage(chart, role, "has ticks that cannot be computed exactly")});
}

std::string TaikoSessionBuilder::RemovedLongNoteMessage(const TaikoResolvedNotes &chart, const LongNoteRole &role,
                                                        const std::string_view why)
{
    std::string message = "Removed a long note that " + std::string(why);
    if (role.partner)
        message += " (its end, line " + std::to_string(chart.notes[*role.partner].note.source.line) +
                   ", is removed with it)";
    return message + ".";
}

void TaikoSessionBuilder::PairLongNote(const std::size_t index, const TaikoResolvedNotes &chart, NoteBuild &build)
{
    const auto &role = chart.roles[index];
    const auto &tail = chart.notes[index];
    if (role.fate == LongNoteFate::Unmatched)
    {
        build.diagnostics.push_back({DiagnosticSeverity::Warning, tail.note.source,
            "Ignored long-note end without a matching active head."});
        return;
    }
    // An Overlapped long note was reported at its head.
    if (role.fate != LongNoteFate::Played)
        return;
    // A copy: Mirror and Random change the head of the note play builds, not the chart.
    CompiledPatternNote head = chart.notes[*role.partner];
    const auto longNoteId = build.nextId;
    build.transform.Apply(head.note);
    AddLongNote(head, tail, build.timeline, build.RangeAt(head.note.position), build.lane, build.session,
                build.nextId, build.diagnostics);
    if (build.nextId > longNoteId)
    {
        build.session.SetNoteScrollMultiplier(longNoteId, head.scrollMultiplier);
        build.collector.RegisterNote(longNoteId, static_cast<TaikoNoteType>(head.note.keyType), head.timing);
    }
}

void TaikoSessionBuilder::AddTapNote(const CompiledPatternNote &compiledNote, NoteBuild &build)
{
    PatternNote source = compiledNote.note;
    const AccuracyRange &profile = build.RangeAt(source.position);
    build.transform.Apply(source);
    const TaikoNoteType type = static_cast<TaikoNoteType>(source.keyType);
    TaikoNoteParts parts = TaikoNoteKindOf(source.keyType).MakeTapNote(source, build.session.Names());
    const NoteId noteId = build.nextId++;
    build.lane.AddNote(std::make_unique<RuleBasedNote>(noteId, compiledNote.timing, profile, std::move(parts.rule),
                                                       std::move(parts.soundPolicy)));
    build.session.SetNotePresentation(noteId, {TapVisualId(type), std::nullopt});
    build.session.SetNoteScrollMultiplier(noteId, compiledNote.scrollMultiplier);
    build.collector.RegisterNote(noteId, type, compiledNote.timing);
}

std::optional<std::string> TaikoSessionBuilder::ConfigureInput(PlaySession &session, ModeInputLayout inputLayout,
                                                               const PlayOptions &play)
{
    // Max strokes: only each column's first assigned keys play; the key overlay follows the same layout.
    auto limited = LimitKeysPerBinding(std::move(inputLayout), static_cast<std::size_t>(TaikoMaxStrokes(play)));
    if (auto *const refused = std::get_if<std::string>(&limited))
        return std::move(*refused);
    inputLayout = std::get<ModeInputLayout>(std::move(limited));
    auto inputMapping = InputMappingOf(inputLayout);
    session.SetInputLayout(std::move(inputLayout));
    session.SetInputMapping(std::move(inputMapping));
    session.SetFreeInputCue(ActionValue(TaikoAction::Don), Cue(session.Names(), DonFreeInput, "UserInputFeedback"));
    session.SetFreeInputCue(ActionValue(TaikoAction::Kat), Cue(session.Names(), KatFreeInput, "UserInputFeedback"));
    return std::nullopt;
}

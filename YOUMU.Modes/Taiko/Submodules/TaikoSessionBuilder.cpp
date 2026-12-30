#include "TaikoSessionBuilder.h"
#include "Mode/Submodules/PlaySessionTypes.h"
#include "Note/Submodules/RuleBasedNote.h"
#include "Parsing/LoadCancellation.h"
#include "Taiko/Results/TaikoResultCollector.h"
#include "Taiko/TaikoModeOptions.h"
#include "TaikoBuildSupport.h"
#include "TaikoNoteKinds.h"
#include "TaikoNoteTransform.h"
#include <array>
#include <string>
#include <utility>
#include <variant>

namespace
{
    std::unique_ptr<TaikoResultCollector> MakeCollector(const TimedChart &chart, const PlaySessionOptions &options,
                                                        const JudgeLevel judgeLevel, const PlaySession &session)
    {
        PlayResultSummary summary;
        summary.patternPath = chart.sourcePath;
        summary.globalOffset = options.globalOffset;
        summary.patternName = chart.name;
        summary.judgementLevel = judgeLevel;
        // The session's options, with Accelerate already resolved to this chart's multiplier.
        summary.playOptions = session.Options();
        return std::make_unique<TaikoResultCollector>(std::move(summary), chart.notes.size());
    }

    void ConfigureHitSounds(PlaySession &session, TimedChart &chart)
    {
        session.SetHitSoundFiles(std::move(chart.hitSoundFiles));
        std::array<std::vector<TimedSoundOverride>, 2> overrides;
        for (const auto &change : chart.soundChanges)
            overrides[static_cast<std::size_t>(change.keyType - 1)].push_back(
                {change.time, session.Names().Intern(change.sound)});
        for (const auto &binding : TimedSoundBindings)
            session.SetSoundOverrides(SoundId(binding.sound), overrides[static_cast<std::size_t>(binding.keyType - 1)]);
    }

    // Adds the chart's notes to the session's one lane, numbered from 1.
    void AddNotes(TimedChart &chart, const PlayOptions &play, const JudgeLevel judgeLevel, PlaySession &session,
                  TaikoResultCollector &collector)
    {
        Lane &lane = session.Gear().CreateLane();
        const AccuracyRange &defaultRange = session.AddAccuracyRange(AccuracyRange("Taiko.Default", judgeLevel));
        const AccuracyRange &syncopationRange = session.AddAccuracyRange(AccuracyRange(
            "Taiko.Syncopation", judgeLevel, AccuracyRange::DefaultLevel50Bands(), RhythmDuration{10'000}));
        TaikoNoteTransform transform(play);
        const bool oneStroke = TaikoMaxStrokes(play) == TaikoMinimumStrokes;
        NoteId id = 1;
        for (auto &note : chart.notes)
        {
            transform.Apply(note);
            // The note looks like its chart type and plays as `played`: with max strokes 1 a big note is an ordinary one.
            const auto type = static_cast<TaikoNoteType>(note.keyType);
            const auto oneStrokeType = oneStroke ? TaikoNoteKindOf(note.keyType).OneStrokeType() : std::nullopt;
            const auto played = oneStrokeType.value_or(type);
            const auto &kind = TaikoNoteKindOf(static_cast<int>(played));
            auto parts = note.longNote ? kind.MakeLongNote(note, session.Names())
                                       : kind.MakeTapNote(note, session.Names());
            // One rule-based note owns the complete interval; presentation keeps
            // the tail time separate from its input and scoring rule.
            lane.AddNote(std::make_unique<RuleBasedNote>(id, note.time,
                                                         note.syncopation ? syncopationRange : defaultRange,
                                                         std::move(parts.rule), std::move(parts.soundPolicy)));
            if (note.longNote)
                session.SetNotePresentation(
                    id, {LongNoteVisualId(type, note), note.longNote->end, std::move(note.longNote->tickTimes)});
            else
                session.SetNotePresentation(id,
                                            {.visualKind = TapVisualId(type), .lastHitVisuals = TaikoLastHitVisuals});
            session.SetNoteScrollMultiplier(id, note.scrollMultiplier);
            collector.RegisterNote(id, played, note.time);
            ++id;
        }
    }

    // Why the player's keys cannot play with these options, or nothing once the session takes them.
    std::optional<std::string> ConfigureInput(PlaySession &session, ModeInputLayout inputLayout,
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

    // The lines, or the Error of a NoteSpeed curve that cannot scroll a measure start (TimedEffects::NoteSpeed).
    std::variant<std::vector<MeasureLinePresentationInfo>, Diagnostic> BuildMeasureLines(const TimedChart &chart,
                                                                                         const SourceLocation &top)
    {
        std::vector<MeasureLinePresentationInfo> lines;
        lines.reserve(chart.measureLines.size());
        for (const auto time : chart.measureLines)
        {
            auto speed = chart.effects.NoteSpeed(time, top, "Measure-line scroll multiplier");
            if (auto *error = std::get_if<Diagnostic>(&speed))
                return std::move(*error);
            lines.push_back({time, std::get<double>(speed)});
        }
        return lines;
    }
} // namespace

ModeLoadResult TaikoSessionBuilder::CreateSession(TimedChart chart, const PlaySessionOptions &options,
                                                  ModeInputLayout inputLayout, const std::stop_token &stop)
{
    // A cancelled build stops at a stage boundary below (Parsing/LoadCancellation.h) and returns no session.
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    options.play.Validate();
    ModeLoadResult result;
    result.diagnostics = std::move(chart.diagnostics);
    const SourceLocation top{chart.sourcePath, 1, 1};
    // Ends the load with a problem of the whole chart, at its first line.
    const auto failed = [&result, &top](std::string message) {
        result.diagnostics.push_back({DiagnosticSeverity::Error, top, std::move(message)});
        return std::move(result);
    };
    const auto judgeLevel = options.play.judgeLevel.value_or(chart.judgementLevel);
    auto session = std::make_unique<PlaySession>();
    // A scroll speed in BPM on a chart whose base BPM leaves no scroll multiplier is that chart's load error.
    if (const auto refused = session->SetPlayOptions(options.play, chart.timing.baseBpm))
        return failed(std::string(*refused));
    auto collector = MakeCollector(chart, options, judgeLevel, *session);
    ConfigureHitSounds(*session, chart);
    AddNotes(chart, options.play, judgeLevel, *session, *collector);
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();

    if (auto refused = ConfigureInput(*session, std::move(inputLayout), options.play))
        return failed(std::move(*refused));
    auto measureLines = BuildMeasureLines(chart, top);
    if (auto *error = std::get_if<Diagnostic>(&measureLines))
    {
        result.diagnostics.push_back(std::move(*error));
        return result;
    }
    session->SetMeasureLines(std::get<std::vector<MeasureLinePresentationInfo>>(std::move(measureLines)));
    if (const auto error = session->SetEffects(std::move(chart.effects).TakeCommands()))
    {
        // The effects as a whole are refused: that problem is reported alone.
        result.diagnostics.clear();
        return failed(error->message);
    }
    session->metronomeBeats = std::move(chart.metronomeBeats);
    session->SetTiming(std::move(chart.timing));
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    session->Gear().Finalize();
    session->SetResultCollector(std::move(collector));
    result.session = std::move(session);
    return result;
}

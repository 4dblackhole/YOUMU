#include "TaikoChartReading.h"
#include "Automation/EffectValidation.h"
#include "Parsing/LoadCancellation.h"
#include "TaikoBuildSupport.h"
#include "TaikoChartNotes.h"
#include "TaikoNoteKinds.h"
#include "Timing/MetronomeBeats.h"
#include "Timing/MusicalTimeline.h"
#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace
{
    // Whether a Syncopation zone holds a note at `position`.
    bool UsesSyncopation(const TimedEffects &effects, const CompiledPatternNote &note)
    {
        const auto *selected = effects.Find(EffectCommandType::SyncopationZone, note.timing);
        if (!selected || selected->command.endValue < .5)
            return false;
        const auto *const zone = std::get_if<SyncopationZoneEffect>(&selected->command.kind);
        if (zone == nullptr)
            return false;
        // The note lies on a 1/(4d) grid when its reduced fraction's denominator divides 4d; testing that needs no
        // product, which a hand-written fraction could overflow.
        const auto denominator = static_cast<std::uint64_t>(note.note.position.fraction.Denominator());
        return std::ranges::none_of(zone->excludedDivisions, [denominator](const std::size_t division) {
            return static_cast<std::uint64_t>(division) * 4 % denominator == 0;
        });
    }

    bool IsPositionWithinMeasure(const MusicalPosition position, const MusicalTimeline &timeline)
    {
        if (position.measure < 0 || position.measure >= MaximumMeasureCount)
            return false;
        return position.fraction >= Rational{} && position.fraction < timeline.MeasureLength(position.measure);
    }

    // The files of the hit sounds the chart uses, and when the sound of each key changes. A change that cannot be
    // played is a diagnostic.
    void ReadHitSounds(const PatternDocument &pattern, const EffectDocument &effects, const MusicalTimeline &timeline,
                       TimedChart &chart)
    {
        std::set<std::string> used;
        for (const auto &note : pattern.notes)
            if (!note.hitSound.empty())
                used.insert(note.hitSound);
        for (const auto &change : effects.hitSoundChanges)
            if (timeline.IsPositionActive(change.position))
                used.insert(change.soundIndex);
        for (const auto &[index, path] : effects.hitSounds)
            if (used.contains(index))
                chart.hitSoundFiles.emplace(ChartSoundId(index),
                                            (effects.sourcePath.parent_path() / path).lexically_normal());

        const auto timed = CompileHitSoundChanges(effects, timeline, [&](const HitSoundChange &change) {
            const bool knownKey = change.keyType == 1 || change.keyType == 2;
            const bool knownSound = knownKey && effects.hitSounds.contains(change.soundIndex);
            if (knownSound && IsPositionWithinMeasure(change.position, timeline))
                return true;
            chart.diagnostics.push_back({DiagnosticSeverity::Error, change.source,
                                         "Hit sound change references an undefined table index, "
                                         "invalid key ID, or a position outside its measure."});
            return false;
        });
        for (std::size_t key = 0; key < timed.size(); ++key)
            for (const auto &change : timed[key])
                chart.soundChanges.push_back(
                    {change.time, static_cast<int>(key) + 1, ChartSoundId(std::string(change.soundIndex))});
    }

    // Gives each note its NoteSpeed multiplier and turns its hit sound index into the sound's ID. The Error of the
    // first note naming an undefined hit sound or standing where the speed cannot scroll (TimedEffects::NoteSpeed).
    std::optional<Diagnostic> ApplyNoteEffects(std::vector<CompiledPatternNote> &notes, const EffectDocument &document,
                                               const TimedEffects &effects)
    {
        for (auto &note : notes)
        {
            const bool named = !note.note.hitSound.empty();
            if (named && !document.hitSounds.contains(note.note.hitSound))
                return Diagnostic{DiagnosticSeverity::Error, note.note.source,
                                  "Note references an undefined YME hit sound index."};
            auto speed = effects.NoteSpeed(note.timing, note.note.source, "Note scroll multiplier");
            if (auto *error = std::get_if<Diagnostic>(&speed))
                return std::move(*error);
            note.scrollMultiplier = std::get<double>(speed);
            // Explicit per-note assignments take precedence over timed defaults.
            if (named)
                note.note.hitSound = ChartSoundId(note.note.hitSound);
        }
        return std::nullopt;
    }

    // Turns the resolved notes into the ones that play, in the order play numbers them, and reports each one it
    // leaves out.
    class PlayedNoteReader final
    {
      public:
        PlayedNoteReader(const TaikoResolvedNotes &source, const MusicalTimeline &timeline, TimedChart &chart) noexcept
            : source_(source), timeline_(timeline), chart_(chart)
        {
        }
        void Read()
        {
            for (std::size_t index = 0; index < source_.notes.size(); ++index) ReadNote(index);
            for (std::size_t index = 0; index < source_.notes.size(); ++index)
                if (IsUnendedHead(index))
                    Report(DiagnosticSeverity::Warning, index, "Ignored long-note head without a matching end.");
        }

      private:
        void Report(const DiagnosticSeverity severity, const std::size_t index, std::string message)
        {
            chart_.diagnostics.push_back({severity, source_.notes[index].note.source, std::move(message)});
        }
        void ReadNote(const std::size_t index)
        {
            const auto action = static_cast<TaikoPatternAction>(source_.notes[index].note.actionType);
            if (action == TaikoPatternAction::LongNoteStart)
                ReportOverlappedHead(index);
            else if (action == TaikoPatternAction::LongNoteEnd)
                ReadLongNote(index);
            else if (action != TaikoPatternAction::Down)
                Report(DiagnosticSeverity::Warning, index, "Ignored unsupported Taiko note action.");
            // Match the original RPG Lane transaction: while a long-note
            // head is waiting for its tail, ordinary Down events in that same
            // lane do not create a second focus target inside the roll.
            else if (source_.places[index] == LongNotePlace::Inside)
                Report(DiagnosticSeverity::Warning, index, "Ignored ordinary note inside an active long note.");
            else
            {
                if (source_.places[index] == LongNotePlace::AtEnd)
                    Report(DiagnosticSeverity::Warning, index,
                           "Ordinary note at the same time as the end of a long note.");
                Add(source_.notes[index], std::nullopt);
            }
        }
        // The Taiko Lane treats a long note as one active head/tail transaction, so long notes never overlap in the
        // lane (GAME-06): the long-note rule keeps the earliest and removes a later one that starts at or before its
        // end. A Played head waits for its tail; a head no tail closes is reported after the others.
        void ReportOverlappedHead(const std::size_t index)
        {
            const auto &role = source_.roles[index];
            if (role.fate == LongNoteFate::Overlapped)
                Report(DiagnosticSeverity::Warning, index,
                       RemovedMessage(role, "starts at or before the end of an earlier long note in the lane"));
            else if (role.fate == LongNoteFate::Uncomputable)
                Report(DiagnosticSeverity::Warning, index,
                       RemovedMessage(role, "has ticks that cannot be computed exactly"));
        }
        // "Removed a long note that <why>", naming the end line removed with it.
        [[nodiscard]] std::string RemovedMessage(const LongNoteRole &role, const std::string_view why) const
        {
            std::string message = "Removed a long note that " + std::string(why);
            if (role.partner)
                message += " (its end, line " + std::to_string(source_.notes[*role.partner].note.source.line) +
                           ", is removed with it)";
            return message + ".";
        }
        void ReadLongNote(const std::size_t tail)
        {
            const auto &role = source_.roles[tail];
            if (role.fate == LongNoteFate::Unmatched)
                Report(DiagnosticSeverity::Warning, tail, "Ignored long-note end without a matching active head.");
            // An Overlapped long note was reported at its head.
            if (role.fate != LongNoteFate::Played)
                return;
            const auto &head = source_.notes[*role.partner];
            auto longNote = TaikoNoteKindOf(head.note.keyType)
                                .ReadLongNote(head, source_.notes[tail], timeline_, chart_.diagnostics);
            if (longNote)
                Add(head, std::move(longNote));
        }
        [[nodiscard]] bool IsUnendedHead(const std::size_t index) const
        {
            const bool head =
                source_.notes[index].note.actionType == static_cast<int>(TaikoPatternAction::LongNoteStart);
            return head && source_.roles[index].fate == LongNoteFate::Unmatched;
        }
        void Add(const CompiledPatternNote &note, std::optional<TimedLongNote> longNote)
        {
            const auto side = TaikoNoteKindOf(note.note.keyType).WrittenSide(note.note);
            chart_.notes.push_back({.time = note.timing,
                                    .keyType = note.note.keyType,
                                    .side = side ? std::optional(ActionValue(*side)) : std::nullopt,
                                    .hitSound = note.note.hitSound,
                                    .scrollMultiplier = note.scrollMultiplier,
                                    .syncopation = UsesSyncopation(chart_.effects, note),
                                    .longNote = std::move(longNote)});
        }

        const TaikoResolvedNotes &source_; // style-allow(reference-member): one call
        const MusicalTimeline &timeline_; // style-allow(reference-member): one call
        TimedChart &chart_; // style-allow(reference-member): one call
    };
} // namespace

std::variant<TimedChart, ModeLoadResult> ReadTaikoChart(const PatternDocument &pattern, const EffectDocument &effects,
                                                        const PlaySessionOptions &options, const std::stop_token &stop)
{
    // A problem that stops the load is reported alone, at the chart's first line, as TaikoMode reports its own checks.
    const auto failed = [](Diagnostic problem) {
        ModeLoadResult result;
        result.diagnostics.push_back(std::move(problem));
        return result;
    };
    const SourceLocation top{pattern.sourcePath, 1, 1};
    if (pattern.mode != "Taiko")
        return failed({DiagnosticSeverity::Error, top, "Taiko charts must explicitly specify Mode: Taiko."});
    // The session refuses these options too; a chart with other problems as well reports this one.
    if (!options.play.ScrollMultiplier(pattern.baseBpm))
        return failed({DiagnosticSeverity::Error, top, std::string(PlayOptions::UnrepresentableScroll)});
    auto built = MusicalTimeline::TryCreate(pattern, options.globalOffset);
    if (const auto *rejection = std::get_if<TimelineRejection>(&built))
        return failed({DiagnosticSeverity::Error, top, rejection->error.message});
    const auto &timeline = std::get<MusicalTimeline>(built);
    if (const auto error = CheckEffectPositions(effects, timeline))
        return failed({DiagnosticSeverity::Error, top, error->message});

    TimedChart chart{.sourcePath = pattern.sourcePath,
                     .name = pattern.name,
                     .judgementLevel = pattern.judgementLevel,
                     .timing = timeline.Timing(),
                     .measureLines = timeline.CompileMeasureStarts(),
                     .effects = {timeline.CompileEffects(effects), options.play.ignoreScrollEffects}};
    auto resolved = ResolveTaikoNotes(timeline.CompileNotes(pattern), timeline);
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    ReadHitSounds(pattern, effects, timeline, chart);
    if (!chart.diagnostics.empty())
    {
        ModeLoadResult result;
        result.diagnostics = std::move(chart.diagnostics);
        return result;
    }
    if (auto error = ApplyNoteEffects(resolved.notes, effects, chart.effects))
        return failed(std::move(*error));
    chart.notes.reserve(resolved.notes.size());
    PlayedNoteReader(resolved, timeline, chart).Read();
    const auto &measures = timeline.MeasureSpans();
    if (options.play.metronome && !measures.empty())
        chart.metronomeBeats =
            CompileQuarterBeats(timeline, static_cast<std::int64_t>(measures.size()) - 1, measures.back().end);
    return chart;
}

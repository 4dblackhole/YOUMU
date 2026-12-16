#pragma once
#include "ParserSupport.h"
#include "Timing/MusicalTimeline.h"

inline void ParseStandaloneTimingCommand(const std::string_view line,
                                         const std::int64_t measure,
                                         const std::size_t lineNumber,
                                         const std::filesystem::path &source,
                                         ParseResult<PatternDocument> &result)
{
    const std::optional<ParsedCommand> command = ParseCommand(line);
    if (!command)
    {
        AddDiagnostic(
            result.diagnostics, source, lineNumber,
            "A timing command requires '#command value' with whitespace before the value.");
        return;
    }

    if (command->name != "measure")
    {
        AddDiagnostic(result.diagnostics, source, lineNumber,
                      "Unsupported YMP timing command: #" + command->name);
        return;
    }

    TimingDirective directive;
    directive.position = {measure, Rational{0, 1}};
    directive.type = TimingDirectiveType::MeasureLength;
    directive.source = {source, lineNumber, 1};
    if (NormalizeCommand(command->argument) == "c")
    {
        directive.ratio = Rational{1, 1};
    }
    else
    {
        const auto ratioPosition = ParseMusicalPosition(command->argument, 0);
        if (!ratioPosition || ratioPosition->fraction <= Rational{0, 1})
        {
            AddDiagnostic(result.diagnostics, source, lineNumber,
                          "#measure requires a positive N/D ratio or C without whitespace "
                          "inside the ratio.");
            return;
        }
        directive.ratio = ratioPosition->fraction;
    }
    result.document.timing.push_back(std::move(directive));
}

inline void ParsePositionedTimingCommand(const std::string_view line,
                                         const std::int64_t measure,
                                         const std::size_t lineNumber,
                                         const std::filesystem::path &source,
                                         ParseResult<PatternDocument> &result)
{
    const std::vector<std::string_view> fields = Split(line, ',');
    if (fields.size() != 2)
    {
        AddDiagnostic(result.diagnostics, source, lineNumber,
                      "A timing directive requires exactly 'N/D, #command value'.");
        return;
    }

    const auto position = ParseMusicalPosition(fields[0], measure);
    if (!position)
    {
        AddDiagnostic(result.diagnostics, source, lineNumber,
                      "The timing directive requires N/D without whitespace inside the ratio.");
        return;
    }

    const std::optional<ParsedCommand> command = ParseCommand(fields[1]);
    if (!command)
    {
        AddDiagnostic(result.diagnostics, source, lineNumber,
                      "A positioned timing command requires '#command value' with whitespace "
                      "before the value.");
        return;
    }

    TimingDirective directive;
    directive.position = *position;
    directive.source = {source, lineNumber, 1};
    if (command->name == "bpm")
    {
        directive.type = TimingDirectiveType::Bpm;
        const std::optional<double> bpm = ParseDouble(command->argument);
        if (!bpm || !IsFinite(*bpm) || *bpm <= 0.0)
        {
            AddDiagnostic(result.diagnostics, source, lineNumber,
                          "#bpm requires a finite value greater than zero.");
            return;
        }
        directive.value = *bpm;
    }
    else if (command->name == "delay")
    {
        directive.type = TimingDirectiveType::DelayMilliseconds;
        const std::optional<double> delay = ParseDouble(command->argument);
        if (!delay || !IsFinite(*delay))
        {
            AddDiagnostic(result.diagnostics, source, lineNumber,
                          "#delay requires a finite millisecond value.");
            return;
        }
        directive.value = *delay;
    }
    else if (command->name == "measure")
    {
        AddDiagnostic(result.diagnostics, source, lineNumber,
                      "#measure must be a standalone command for the current measure.");
        return;
    }
    else
    {
        AddDiagnostic(result.diagnostics, source, lineNumber,
                      "Unsupported YMP timing command: #" + command->name);
        return;
    }
    result.document.timing.push_back(std::move(directive));
}

[[nodiscard]] inline std::vector<Rational> BuildMeasureLengths(const PatternDocument &document)
{
    std::int64_t maximumMeasure = 0;
    std::map<std::int64_t, Rational> changes;
    for (const TimingDirective &directive : document.timing)
    {
        maximumMeasure = std::max(maximumMeasure, directive.position.measure);
        if (directive.type == TimingDirectiveType::MeasureLength)
        {
            changes[directive.position.measure] = directive.ratio;
        }
    }
    for (const PatternNote &note : document.notes)
    {
        maximumMeasure = std::max(maximumMeasure, note.position.measure);
    }

    std::vector<Rational> lengths(static_cast<std::size_t>(maximumMeasure + 1), Rational{1, 1});
    Rational currentLength{1, 1};
    for (std::int64_t measure = 0; measure <= maximumMeasure; ++measure)
    {
        if (const auto change = changes.find(measure); change != changes.end())
        {
            currentLength = change->second;
        }
        lengths[static_cast<std::size_t>(measure)] = currentLength;
    }
    return lengths;
}

inline void RemoveOutOfMeasureEntries(ParseResult<PatternDocument> &result)
{
    const std::vector<Rational> measureLengths = BuildMeasureLengths(result.document);
    const auto isOutsideMeasure = [&measureLengths](const MusicalPosition &position) {
        return position.measure < 0 || position.fraction < Rational{0, 1} ||
               position.fraction >=
                   measureLengths.at(static_cast<std::size_t>(position.measure));
    };

    std::erase_if(result.document.notes, [&result, &isOutsideMeasure](const PatternNote &note) {
        if (!isOutsideMeasure(note.position))
        {
            return false;
        }
        AddDiagnostic(result.diagnostics, note.source.file, note.source.line,
                      "The note lies outside the current measure and was ignored.",
                      DiagnosticSeverity::Warning);
        return true;
    });

    std::erase_if(result.document.timing,
                  [&result, &isOutsideMeasure, &measureLengths](const TimingDirective &directive)
                  {
                      const bool closedDelayEnd =
                          directive.type == TimingDirectiveType::DelayMilliseconds &&
                          directive.position.fraction ==
                              measureLengths.at(static_cast<std::size_t>(directive.position.measure));
                      if (directive.type == TimingDirectiveType::MeasureLength || closedDelayEnd ||
                          !isOutsideMeasure(directive.position))
                      {
                          return false;
                      }
                      AddDiagnostic(result.diagnostics, directive.source.file, directive.source.line,
                                    "The timing directive lies outside the current measure and was ignored.",
                                    DiagnosticSeverity::Warning);
                      return true;
                  });
}

// Removes the timing directive or note at `entry`'s line; false when no entry has that line.
[[nodiscard]] inline bool RemoveEntryAt(PatternDocument &document, const SourceLocation &entry)
{
    const auto atLine = [&entry](const auto &item) {
        return item.source.line == entry.line && item.source.file == entry.file;
    };
    if (const auto directive = std::ranges::find_if(document.timing, atLine); directive != document.timing.end())
    {
        document.timing.erase(directive);
        return true;
    }
    if (const auto note = std::ranges::find_if(document.notes, atLine); note != document.notes.end())
    {
        document.notes.erase(note);
        return true;
    }
    return false;
}

// A hand-edited file may hold a line the timeline cannot time (a fraction too fine to compute exactly, a time past the
// microsecond clock). Each such directive or note is ignored with a Warning on its line, and the rest loads. A header
// value it cannot time (Base BPM, Pattern Offset) stays an error of the file. Each ignored line rebuilds the timeline
// once; a file without one builds it once.
inline void RemoveUntimeableEntries(ParseResult<PatternDocument> &result)
{
    // A file that already failed reports its own errors first.
    if (!result.Succeeded())
        return;
    while (true)
    {
        const auto timeline = MusicalTimeline::TryCreate(result.document);
        const auto *rejection = std::get_if<TimelineRejection>(&timeline);
        if (rejection == nullptr)
            return;
        if (!rejection->entry || !RemoveEntryAt(result.document, *rejection->entry))
        {
            AddDiagnostic(result.diagnostics, result.document.sourcePath, 1, rejection->error.message);
            return;
        }
        AddDiagnostic(result.diagnostics, rejection->entry->file, rejection->entry->line,
                      rejection->error.message + " The line was ignored.", DiagnosticSeverity::Warning);
    }
}

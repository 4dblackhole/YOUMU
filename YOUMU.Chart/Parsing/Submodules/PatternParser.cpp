#include "Parsing/Submodules/PatternTiming.h"
#include <limits>
#include <set>

namespace
{
[[nodiscard]] bool IsUsableBackgroundOffset(const double offset)
{
    return IsFinite(offset) && std::abs(offset) <= std::numeric_limits<float>::max() / 4.0;
}

// A `--` or `---` line ends the current measure of [Pattern] or [Time Signature]; `---` also starts a new
// notation system. False when the section would pass the measure limit: its later lines are ignored, with a Warning
// on this line.
[[nodiscard]] bool ParseMeasureSeparator(const std::string_view line, const std::string &section,
                                         std::int64_t &patternMeasure, std::int64_t &timingMeasure,
                                         const std::size_t lineNumber, ParseResult<PatternDocument> &result)
{
    std::int64_t *nextMeasure = nullptr;
    if (section == "Pattern")
    {
        nextMeasure = &patternMeasure;
    }
    else if (section == "Time Signature")
    {
        nextMeasure = &timingMeasure;
    }
    if (nextMeasure == nullptr)
    {
        return true;
    }
    if (*nextMeasure >= MaximumMeasureCount - 1)
    {
        AddDiagnostic(result.diagnostics, result.document.sourcePath, lineNumber,
                      "A chart may contain at most 100,000 measures. The lines after this one in the section were "
                      "ignored.",
                      DiagnosticSeverity::Warning);
        return false;
    }
    ++*nextMeasure;
    if (line == "---")
    {
        result.document.systemBreakMeasures.push_back(*nextMeasure);
    }
    return true;
}

void ParsePatternNoteLine(const std::string_view line, const std::int64_t measure, const std::size_t lineNumber,
                          std::size_t &sourceOrder, ParseResult<PatternDocument> &result)
{
    const auto &sourcePath = result.document.sourcePath;
    const std::vector<std::string_view> fields = Split(line, ',');
    if (fields.size() < 3)
    {
        AddDiagnostic(result.diagnostics, sourcePath, lineNumber,
                      "A pattern note requires position, key type and action type.");
        return;
    }
    const std::optional<int> keyType = ParseInteger<int>(fields[1]);
    const std::optional<int> actionType = ParseInteger<int>(fields[2]);
    PatternNote note;
    const auto position = ParseMusicalPosition(fields[0], measure);
    if (!position || !keyType || !actionType)
    {
        AddDiagnostic(
            result.diagnostics, sourcePath, lineNumber,
            "The pattern note contains an invalid position or integer field.");
        return;
    }
    note.position = *position;
    note.keyType = *keyType;
    note.actionType = *actionType;
    if (fields.size() > 3)
        note.hitSound = std::string(fields[3]);
    for (std::size_t index = 4; index < fields.size(); ++index)
    {
        note.extraData.emplace_back(fields[index]);
    }
    note.source = {sourcePath, lineNumber, 1};
    note.sourceOrder = sourceOrder++;
    result.document.notes.push_back(std::move(note));
}

// The romanized maker line without a number, the first maker's wherever it stands: files from before each maker had a
// line keep it above the makers. FinishPattern gives it to that maker.
struct FirstMakerRomanized
{
    std::string name;
    std::size_t lineNumber{};
};

constexpr std::string_view RomanizedMakerKey = "Romanized Pattern Maker";

// Gives the maker the romanized name of a line. A maker that already has one keeps it: the second is never given to
// somebody else.
void RomanizeMaker(PatternMaker &maker, const std::string_view romanized, const std::size_t lineNumber,
                   ParseResult<PatternDocument> &result)
{
    if (maker.romanized.empty())
        maker.romanized = std::string(romanized);
    else if (!romanized.empty())
        AddDiagnostic(result.diagnostics, result.document.sourcePath, lineNumber,
                      "A pattern maker has more than one romanized name; the first one counts.",
                      DiagnosticSeverity::Warning);
}

// A `Romanized Pattern Maker` line. One with a number (or any other suffix, as the makers' lines) belongs to the maker
// line before it.
void ParseRomanizedMaker(const std::string_view key, const std::string_view value, const std::size_t lineNumber,
                         std::optional<FirstMakerRomanized> &first, ParseResult<PatternDocument> &result)
{
    // An empty line names nobody yet.
    if (value.empty())
        return;
    if (key != RomanizedMakerKey)
    {
        if (!result.document.makers.empty())
            RomanizeMaker(result.document.makers.back(), value, lineNumber, result);
        else
            AddDiagnostic(result.diagnostics, result.document.sourcePath, lineNumber,
                          "A numbered romanized maker line must follow its Pattern Maker line.",
                          DiagnosticSeverity::Warning);
        return;
    }
    if (!first)
        first = FirstMakerRomanized{std::string(value), lineNumber};
    else
        AddDiagnostic(result.diagnostics, result.document.sourcePath, lineNumber,
                      "A pattern maker has more than one romanized name; the first one counts.",
                      DiagnosticSeverity::Warning);
}

// A `Key: value` line outside [Pattern] and [Time Signature].
void ParseMetadataField(const std::string_view line, const std::string &section, const std::size_t lineNumber,
                        std::optional<FirstMakerRomanized> &firstMakerRomanized, ParseResult<PatternDocument> &result)
{
    const auto &sourcePath = result.document.sourcePath;
    const auto [key, value] = SplitKeyValue(line);
    if (key == "Version")
    {
        if (const std::optional<int> version = ParseInteger<int>(value))
        {
            result.document.version = *version;
        }
        else
        {
            AddDiagnostic(result.diagnostics, sourcePath, lineNumber,
                          "Version must be an integer.");
        }
    }
    else if (key == "Effect file")
        result.document.effectFile = utf8::PathFromUtf8Lossy(value);
    else if (key == "BG")
    {
        const auto path = utf8::PathFromUtf8Lossy(value).lexically_normal();
        if (path.has_root_path() || std::ranges::find(path, std::filesystem::path{".."}) != path.end())
            AddDiagnostic(result.diagnostics, sourcePath, lineNumber, "BG must be relative to the song folder's BG folder.");
        else
            result.document.backgroundFile = path;
    }
    else if (key == "offset")
    {
        const auto comma = value.find(',');
        const std::optional<double> x =
            comma == std::string_view::npos ? std::nullopt : ParseDouble(value.substr(0, comma));
        const std::optional<double> y = x ? ParseDouble(value.substr(comma + 1)) : std::nullopt;
        if (x)
            result.document.backgroundOffsetX = *x;
        if (y)
            result.document.backgroundOffsetY = *y;
        if (!y || !IsUsableBackgroundOffset(*x) || !IsUsableBackgroundOffset(*y))
            AddDiagnostic(result.diagnostics, sourcePath, lineNumber,
                          "Background offset requires finite x, y values.");
    }
    else if (key == "Romanized Pattern Name")
        result.document.romanizedName = std::string(value);
    else if (key.starts_with(RomanizedMakerKey))
        ParseRomanizedMaker(key, value, lineNumber, firstMakerRomanized, result);
    else if (StartsWithInsensitive(key, "Pattern Maker") &&
             !StartsWithInsensitive(key, "Pattern Maker Count"))
        result.document.makers.push_back({std::string(value), {}});
    else if (key == "Pattern Name")
        result.document.name = std::string(value);
    else if (key == "Mode")
        result.document.mode = std::string(value);
    else if (key == "Pattern Offset")
    {
        const std::optional<double> offset = ParseDouble(value);
        if (offset)
        {
            result.document.patternOffsetMilliseconds = *offset;
        }
        if (!offset || !IsFinite(*offset))
        {
            AddDiagnostic(result.diagnostics, sourcePath, lineNumber,
                          "Pattern Offset requires a finite millisecond value.");
        }
    }
    else if (key == "Preview Time")
    {
        // It only places song select's preview, so a bad value is a warning and leaves the chart without one, even
        // after an earlier good line. An empty value is no position.
        const std::optional<std::int64_t> preview = ParseInteger<std::int64_t>(value);
        const bool usable = preview && *preview >= 0;
        result.document.previewMilliseconds = usable ? preview : std::nullopt;
        if (!usable && !value.empty())
            AddDiagnostic(result.diagnostics, sourcePath, lineNumber,
                          "Preview Time must be a whole number of milliseconds, 0 or more; the preview starts at the "
                          "beginning.",
                          DiagnosticSeverity::Warning);
    }
    else if (key == "Base BPM")
    {
        // An invalid field still sets the tempo to the number it starts with ("-5x" reads as -5), so
        // FinishPattern also reports a tempo that is not greater than zero.
        const std::optional<DoublePrefix> bpm = ReadDoublePrefix(value);
        if (bpm)
        {
            result.document.baseBpm = bpm->value;
        }
        if (!bpm || !bpm->wholeField || !IsFinite(result.document.baseBpm))
        {
            AddDiagnostic(result.diagnostics, sourcePath, lineNumber,
                          "Base BPM requires a finite numeric value.");
        }
    }
    else if (key == "JudgeLevel")
    {
        const std::optional<double> number = ParseDouble(value);
        const auto level = number ? JudgeLevel::From(*number) : std::nullopt;
        if (!level)
        {
            AddDiagnostic(result.diagnostics, sourcePath, lineNumber,
                          "JudgeLevel must be 1.00..100.00 in steps of 0.01.");
        }
        else
            result.document.judgementLevel = *level;
    }
    else if (key == "HP")
    {
        const std::optional<double> number = ParseDouble(value);
        const auto level = number ? HpLevel::From(*number) : std::nullopt;
        if (!level)
            AddDiagnostic(result.diagnostics, sourcePath, lineNumber,
                          "HP must be 1.00..100.00 in steps of 0.01.");
        else
            result.document.hpLevel = *level;
    }
    else if (key == "Tags")
    {
        for (const std::string_view tag : Split(value, ','))
            result.document.tags.emplace_back(tag);
    }
    else if (section == "HitSounds")
    {
        AddDiagnostic(result.diagnostics, sourcePath, lineNumber, "Hit sound tables belong in YME [HitSounds].");
    }
    else if (key != "Pattern Maker Count")
        AddDiagnostic(result.diagnostics, sourcePath, lineNumber,
                      "Unknown pattern field: " + std::string(key), DiagnosticSeverity::Warning);
}

// Checks that need the whole file, then drops out-of-measure entries and puts breaks and notes in order.
void FinishPattern(const std::optional<FirstMakerRomanized> &firstMakerRomanized, ParseResult<PatternDocument> &result)
{
    if (firstMakerRomanized)
    {
        // Without a maker line the name is kept on a maker without a name, so saving does not lose it.
        if (result.document.makers.empty())
            result.document.makers.emplace_back();
        RomanizeMaker(result.document.makers.front(), firstMakerRomanized->name, firstMakerRomanized->lineNumber, result);
    }
    if (result.document.baseBpm <= 0.0)
    {
        AddDiagnostic(result.diagnostics, result.document.sourcePath, 1, "Base BPM must be greater than zero.");
    }
    RemoveOutOfMeasureEntries(result);
    RemoveUntimeableEntries(result);
    std::ranges::sort(result.document.systemBreakMeasures);
    const auto duplicateBreaks = std::ranges::unique(result.document.systemBreakMeasures);
    result.document.systemBreakMeasures.erase(duplicateBreaks.begin(), duplicateBreaks.end());
    std::ranges::stable_sort(result.document.notes,
                             [](const PatternNote &left, const PatternNote &right) {
                                 if (left.position != right.position)
                                 {
                                     return left.position < right.position;
                                 }
                                 return left.sourceOrder < right.sourceOrder;
                             });
}
} // namespace

ParseResult<PatternDocument> ChartParser::ParsePattern(const std::string_view utf8,
                                                       std::filesystem::path source) const
{
    ParseResult<PatternDocument> result;
    result.document.sourcePath = std::move(source);
    const auto &sourcePath = result.document.sourcePath;
    std::string section;
    std::int64_t timingMeasure = 0;
    std::int64_t patternMeasure = 0;
    std::size_t sourceOrder = 0;
    std::optional<FirstMakerRomanized> firstMakerRomanized;
    // Sections that passed the measure limit; their later lines are ignored.
    std::set<std::string, std::less<>> fullSections;

    for (const auto &[lineNumber, rawLine] : EnumerateLines(utf8))
    {
        const std::string_view line = Trim(rawLine);
        if (line.empty() || StartsWithInsensitive(line, "//"))
        {
            continue;
        }
        if (line.front() == '[' && line.back() == ']')
        {
            section = std::string(Trim(line.substr(1, line.size() - 2)));
            continue;
        }
        if (fullSections.contains(section))
        {
            continue;
        }
        if (line == "--" || line == "---")
        {
            if (!ParseMeasureSeparator(line, section, patternMeasure, timingMeasure, lineNumber, result))
            {
                fullSections.insert(section);
            }
            continue;
        }

        if (section == "Pattern")
        {
            ParsePatternNoteLine(line, patternMeasure, lineNumber, sourceOrder, result);
            continue;
        }

        if (section == "Time Signature")
        {
            if (line.front() == '#')
            {
                ParseStandaloneTimingCommand(line, timingMeasure, lineNumber, sourcePath, result);
                continue;
            }
            ParsePositionedTimingCommand(line, timingMeasure, lineNumber, sourcePath, result);
            continue;
        }

        ParseMetadataField(line, section, lineNumber, firstMakerRomanized, result);
    }

    FinishPattern(firstMakerRomanized, result);
    return result;
}

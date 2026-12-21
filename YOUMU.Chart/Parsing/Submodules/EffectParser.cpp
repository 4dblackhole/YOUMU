#include "Automation/AutomationCurves.h"
#include "Automation/EffectCommandKinds.h"
#include "Automation/EffectValidation.h"
#include "Automation/InterpolationExpression.h"
#include "Parsing/Submodules/ParserSupport.h"
#include <set>

namespace
{
// YME counts measures from one; MusicalPosition counts them from zero.
constexpr std::int64_t FirstYmeMeasure = 1;
// The only YME format version this parser reads.
constexpr int SupportedYmeVersion = 1;
// Exclude takes beat divisors 1..1024 (the range its error message names).
constexpr std::size_t SmallestExcludedDivision = 1;
constexpr std::size_t LargestExcludedDivision = 1024;

// A line's value, or why the line is rejected (its diagnostic).
template <class T> using Parsed = std::variant<T, EditError>;

Parsed<MusicalPosition> Position(std::string_view measureText, std::string_view fraction)
{
const std::optional<std::int64_t> measure = ParseInteger<std::int64_t>(measureText);
const bool oneBased = measure && *measure >= FirstYmeMeasure;
const auto position = oneBased ? ParseMusicalPosition(fraction, *measure - FirstYmeMeasure) : std::nullopt;
if (!position)
    return EditError{"Expected a one-based measure and N/D position."};
return *position;
}
// A point takes Value; an area takes From and To.
[[nodiscard]] bool IsValueOption(std::string_view key, bool area)
{
if (area)
    return key == "From" || key == "To";
return key == "Value";
}
[[nodiscard]] bool HasRequiredValueOptions(const std::set<std::string> &seen, bool area)
{
if (!area)
    return seen.contains("Value");
return seen.contains("From") && seen.contains("To") && seen.contains("Curve");
}
[[nodiscard]] bool IsCommandSection(std::string_view section)
{
return section == "Speed" || section == "Sounds" || section == "Zone";
}
[[nodiscard]] bool IsKnownSection(std::string_view section)
{
return section == "Interpolation" || section == "HitSounds" || IsCommandSection(section);
}
// Sets the command's kind and returns the token after its name.
[[nodiscard]] Parsed<std::string> SetCommandKind(EffectCommand &c, std::string_view section,
                                                 std::string_view commandText)
{
std::istringstream tokens{std::string(commandText)};
std::string name, target, extra;
tokens >> name >> target;
if (tokens >> extra)
    return EditError{"Unexpected effect command argument."};
if (section == "Speed" && name == "#ScrollSpeed")
    c.kind = MakeEffectKind(EffectCommandType::ScrollSpeed);
else if (section == "Speed" && name == "#NoteSpeed")
    c.kind = MakeEffectKind(EffectCommandType::NoteSpeed);
else if (section == "Speed" && name == "#OverallSpeed")
    c.kind = MakeEffectKind(EffectCommandType::OverallSpeed);
else if (section == "Sounds" && name == "#Volume")
    c.kind = MakeEffectKind(EffectCommandType::BusVolume);
else if (section == "Sounds" && name == "#ReverbSend")
    c.kind = MakeEffectKind(EffectCommandType::ReverbSend);
else if (section == "Sounds" && name == "#LowPassCutoff")
    c.kind = MakeEffectKind(EffectCommandType::LowPassCutoff);
else if (section == "Sounds" && name == "#HighPassCutoff")
    c.kind = MakeEffectKind(EffectCommandType::HighPassCutoff);
else if (section == "Zone" && name == "#Syncopation")
    c.kind = MakeEffectKind(EffectCommandType::SyncopationZone);
else if (section == "Zone" && (name == "#Highlight" || name == "#Kiai")) // #Kiai is the old name
    c.kind = MakeEffectKind(EffectCommandType::Highlight);
else if (section == "Zone" && name == "#MeasureLineVisible")
    c.kind = MakeEffectKind(EffectCommandType::MeasureLineVisible);
else
    return EditError{"Unknown command or wrong effect section."};
return target;
}
// Takes one Name=Value option into the command; `seen` holds the names taken so far.
[[nodiscard]] std::optional<EditError> TakeOption(EffectCommand &c, const IEffectCommandKind &kind,
                                                  std::string_view field, std::set<std::string> &seen)
{
const auto equal = field.find('=');
if (equal == std::string_view::npos)
    return EditError{"Effect options require Name=Value."};
const auto key = std::string(Trim(field.substr(0, equal)));
const auto value = Trim(field.substr(equal + 1));
if (!seen.insert(key).second)
    return EditError{"Duplicate effect option."};
if (key == "Exclude" && kind.AcceptsExclude(c))
{
    for (const auto item : Split(value, '|'))
    {
        const std::optional<std::size_t> division = ParseInteger<std::size_t>(item);
        const bool inRange = division && *division >= SmallestExcludedDivision;
        if (!inRange || *division > LargestExcludedDivision)
            return EditError{"Exclude requires beat divisors 1..1024 separated by |."};
        // Only a syncopation zone accepts Exclude.
        std::get<SyncopationZoneEffect>(c.kind).excludedDivisions.push_back(*division);
    }
}
else if (key == "Curve" && c.endPosition)
    c.curve = CurveNamed(std::string(value));
else if (kind.TakesValues() && IsValueOption(key, c.endPosition.has_value()))
{
    const std::optional<double> number = ParseDouble(value);
    if (!number || !std::isfinite(*number))
        return EditError{"Effect value must be finite."};
    if (key == "To")
        c.endValue = *number;
    else
        c.beginValue = *number;
    if (key == "Value")
        c.endValue = *number;
}
else
    return EditError{"Unsupported option for this effect."};
return std::nullopt;
}
Parsed<EffectCommand> ParseCommand(std::string_view section, const std::vector<std::string_view> &fields)
{
if (fields.size() < 3)
    return EditError{"An effect requires measure, N/D and command."};
EffectCommand c;
auto position = Position(fields[0], fields[1]);
if (auto *error = std::get_if<EditError>(&position))
    return std::move(*error);
c.position = std::get<MusicalPosition>(position);
std::size_t commandIndex = 2;
if (fields[2] == "Area")
{
    if (fields.size() < 6)
        return EditError{"Area requires end measure, N/D and command."};
    auto end = Position(fields[3], fields[4]);
    if (auto *error = std::get_if<EditError>(&end))
        return std::move(*error);
    c.endPosition = std::get<MusicalPosition>(end);
    if (*c.endPosition <= c.position)
        return EditError{"Area end must follow its start."};
    commandIndex = 5;
}
auto target = SetCommandKind(c, section, fields[commandIndex]);
if (auto *error = std::get_if<EditError>(&target))
    return std::move(*error);
const auto &kind = EffectCommandKindFor(c.Type());
if (auto error = kind.AcceptParsedTarget(c, std::get<std::string>(target)))
    return std::move(*error);
std::set<std::string> seen;
for (std::size_t i = commandIndex + 1; i < fields.size(); ++i)
{
    if (auto error = TakeOption(c, kind, fields[i], seen))
        return std::move(*error);
}
if (kind.TakesValues() && !HasRequiredValueOptions(seen, c.endPosition.has_value()))
    return EditError{"Point requires Value; Area requires From, To and Curve."};
return c;
}
void ResolveCurves(EffectDocument &document, const CompiledInterpolations &expressions,
               std::vector<Diagnostic> &diagnostics, const std::filesystem::path &source)
{
// Resolve curves after all sections, allowing definitions after uses.
for (auto &c : document.commands)
{
    std::optional<EditError> error;
    if (c.endPosition)
        error = TryResolveInterpolation(c, expressions);
    if (!error)
        error = CheckEffectCommand(c);
    if (error)
        AddDiagnostic(diagnostics, source, c.source.line, std::move(error->message));
}
}

// What the lines read so far have built, and the section the next line belongs to.
struct EffectFileReader
{
    EffectDocument document;
    CompiledInterpolations expressions;
    std::string section;

    [[nodiscard]] std::optional<EditError> ReadLine(std::size_t lineNumber, std::string_view line);
    [[nodiscard]] std::optional<EditError> ReadEntry(std::string_view key, std::string_view value);
    [[nodiscard]] std::optional<EditError> ReadCommandLine(std::size_t lineNumber, std::string_view line);
};

std::optional<EditError> EffectFileReader::ReadLine(std::size_t lineNumber, std::string_view line)
{
if (line.front() == '[' && line.back() == ']')
{
    section = std::string(Trim(line.substr(1, line.size() - 2)));
    if (!IsKnownSection(section))
        return EditError{"Unknown YME section."};
    return std::nullopt;
}
if (IsCommandSection(section))
    return ReadCommandLine(lineNumber, line);
const auto [key, value] = SplitKeyValue(line);
return ReadEntry(key, value);
}

// A Key: Value line: the version before any section, a hit-sound table entry, or a named curve.
std::optional<EditError> EffectFileReader::ReadEntry(std::string_view key, std::string_view value)
{
if (section.empty() && key == "Version")
{
    const std::optional<int> version = ParseInteger<int>(value);
    if (version)
        document.version = *version;
    if (!version || *version != SupportedYmeVersion)
        return EditError{"YME Version must be 1."};
}
else if (section == "HitSounds")
{
    const bool named = !key.empty() && !value.empty();
    if (!named || !document.hitSounds.emplace(std::string(key), utf8::PathFromUtf8Lossy(value)).second)
        return EditError{"A hit sound requires a unique index and path."};
}
else if (section == "Interpolation")
{
    const bool usableName = !key.empty() && !BuiltInCurveNamed(key);
    if (!usableName || value.empty() || !document.interpolations.emplace(std::string(key), std::string(value)).second)
        return EditError{"An interpolation requires a unique non-reserved name and expression."};
    auto parsed = InterpolationExpression::Parse(value);
    if (auto *issue = std::get_if<InterpolationSyntaxIssue>(&parsed))
        return EditError{std::move(issue->message)};
    expressions.emplace(std::string(key), std::make_shared<const InterpolationExpression>(
                                              std::move(std::get<InterpolationExpression>(parsed))));
}
else
    return EditError{"Expected a YME section."};
return std::nullopt;
}

// A line of [Speed], [Sounds] or [Zone]: a hit-sound change or an effect command.
std::optional<EditError> EffectFileReader::ReadCommandLine(std::size_t lineNumber, std::string_view line)
{
const auto fields = Split(line, ',');
const SourceLocation source{document.sourcePath, lineNumber, 1};
if (section == "Sounds" && fields.size() == 3 && fields[2].starts_with("#HitSound "))
{
    HitSoundChange c;
    auto position = Position(fields[0], fields[1]);
    if (auto *error = std::get_if<EditError>(&position))
        return std::move(*error);
    c.position = std::get<MusicalPosition>(position);
    std::istringstream tokens{std::string(fields[2])};
    std::string command, target, extra;
    tokens >> command >> target >> c.soundIndex;
    const bool knownKey = target == "Don" || target == "Kat";
    const bool wellFormed = command == "#HitSound" && knownKey && !c.soundIndex.empty();
    if (!wellFormed || (tokens >> extra))
        return EditError{"HitSound requires Don/Kat and a table index."};
    c.keyType = target == "Don" ? 1 : 2;
    c.source = source;
    document.hitSoundChanges.push_back(std::move(c));
    return std::nullopt;
}
auto command = ParseCommand(section, fields);
if (auto *error = std::get_if<EditError>(&command))
    return std::move(*error);
auto &c = std::get<EffectCommand>(command);
c.source = source;
document.commands.push_back(std::move(c));
return std::nullopt;
}

} // namespace
ParseResult<EffectDocument> ChartParser::ParseEffect(std::string_view utf8, std::filesystem::path source) const
{
ParseResult<EffectDocument> result;
EffectFileReader reader;
auto &document = reader.document;
document.sourcePath = std::move(source);
const auto &sourcePath = document.sourcePath;
for (const auto &[lineNumber, raw] : EnumerateLines(utf8))
{
    const auto line = Trim(raw);
    if (line.empty() || StartsWithInsensitive(line, "//"))
        continue;
    if (auto error = reader.ReadLine(lineNumber, line))
        AddDiagnostic(result.diagnostics, sourcePath, lineNumber, std::move(error->message));
}
ResolveCurves(document, reader.expressions, result.diagnostics, sourcePath);
for (const auto &c : document.hitSoundChanges)
{
    if (!document.hitSounds.contains(c.soundIndex))
        AddDiagnostic(result.diagnostics, sourcePath, c.source.line, "Undefined hit sound table index.");
}
result.document = std::move(document);
return result;
}

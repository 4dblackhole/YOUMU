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

MusicalPosition Position(std::string_view measureText, std::string_view fraction)
{
const std::optional<std::int64_t> measure = ParseInteger<std::int64_t>(measureText);
const bool oneBased = measure && *measure >= FirstYmeMeasure;
const auto position = oneBased ? ParseMusicalPosition(fraction, *measure - FirstYmeMeasure) : std::nullopt;
if (!position)
    throw std::invalid_argument("Expected a one-based measure and N/D position.");
return *position;
}
[[nodiscard]] bool IsScrollSpeedTarget(std::string_view target)
{
return target == "Whole" || target == "Separate";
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
[[nodiscard]] std::string SetCommandKind(EffectCommand &c, std::string_view section, std::string_view commandText)
{
std::istringstream tokens{std::string(commandText)};
std::string name, target, extra;
tokens >> name >> target;
if (tokens >> extra)
    throw std::invalid_argument("Unexpected effect command argument.");
if (section == "Speed" && name == "#ScrollSpeed" && IsScrollSpeedTarget(target))
    c.kind = MakeEffectKind(target == "Whole" ? EffectCommandType::ScrollSpeed : EffectCommandType::NoteSpeed);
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
    throw std::invalid_argument("Unknown command or wrong effect section.");
return target;
}
EffectCommand ParseCommand(std::string_view section, const std::vector<std::string_view> &fields)
{
if (fields.size() < 3)
    throw std::invalid_argument("An effect requires measure, N/D and command.");
EffectCommand c;
c.position = Position(fields[0], fields[1]);
std::size_t commandIndex = 2;
if (fields[2] == "Area")
{
    if (fields.size() < 6)
        throw std::invalid_argument("Area requires end measure, N/D and command.");
    c.endPosition = Position(fields[3], fields[4]);
    if (*c.endPosition <= c.position)
        throw std::invalid_argument("Area end must follow its start.");
    commandIndex = 5;
}
const std::string target = SetCommandKind(c, section, fields[commandIndex]);
const auto &kind = EffectCommandKindFor(c.Type());
kind.AcceptParsedTarget(c, target);
std::set<std::string> seen;
for (std::size_t i = commandIndex + 1; i < fields.size(); ++i)
{
    const auto equal = fields[i].find('=');
    if (equal == std::string_view::npos)
        throw std::invalid_argument("Effect options require Name=Value.");
    const auto key = std::string(Trim(fields[i].substr(0, equal)));
    const auto value = Trim(fields[i].substr(equal + 1));
    if (!seen.insert(key).second)
        throw std::invalid_argument("Duplicate effect option.");
    if (key == "Exclude" && kind.AcceptsExclude(c))
    {
        for (const auto item : Split(value, '|'))
        {
            const std::optional<std::size_t> division = ParseInteger<std::size_t>(item);
            if (!division || *division < SmallestExcludedDivision || *division > LargestExcludedDivision)
                throw std::invalid_argument("Exclude requires beat divisors 1..1024 separated by |.");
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
            throw std::invalid_argument("Effect value must be finite.");
        if (key == "To")
            c.endValue = *number;
        else
            c.beginValue = *number;
        if (key == "Value")
            c.endValue = *number;
    }
    else
        throw std::invalid_argument("Unsupported option for this effect.");
}
if (kind.TakesValues() && !HasRequiredValueOptions(seen, c.endPosition.has_value()))
    throw std::invalid_argument("Point requires Value; Area requires From, To and Curve.");
return c;
}
void ResolveCurves(EffectDocument &document, const CompiledInterpolations &expressions,
               std::vector<Diagnostic> &diagnostics, const std::filesystem::path &source)
{
// Resolve curves after all sections, allowing definitions after uses.
for (auto &c : document.commands)
{
    try
    {
        if (c.endPosition)
            ResolveInterpolation(c, expressions);
        ValidateEffectCommand(c);
    }
    catch (const std::exception &error)
    {
        AddDiagnostic(diagnostics, source, c.source.line, error.what());
    }
}
}

} // namespace
ParseResult<EffectDocument> ChartParser::ParseEffect(std::string_view utf8, std::filesystem::path source) const
{
ParseResult<EffectDocument> result;
auto &document = result.document;
document.sourcePath = std::move(source);
const auto &sourcePath = result.document.sourcePath;
CompiledInterpolations expressions;
std::string section;
for (const auto &[lineNumber, raw] : EnumerateLines(utf8))
{
    const auto line = Trim(raw);
    if (line.empty() || StartsWithInsensitive(line, "//"))
        continue;
    try
    {
        if (line.front() == '[' && line.back() == ']')
        {
            section = std::string(Trim(line.substr(1, line.size() - 2)));
            if (!IsKnownSection(section))
                throw std::invalid_argument("Unknown YME section.");
            continue;
        }
        const auto [key, value] = SplitKeyValue(line);
        if (section.empty() && key == "Version")
        {
            const std::optional<int> version = ParseInteger<int>(value);
            if (version)
                document.version = *version;
            if (!version || *version != SupportedYmeVersion)
                throw std::invalid_argument("YME Version must be 1.");
        }
        else if (section == "HitSounds")
        {
            if (key.empty() || value.empty() ||
                !document.hitSounds.emplace(std::string(key), PathFromUtf8(value)).second)
                throw std::invalid_argument("A hit sound requires a unique index and path.");
        }
        else if (section == "Interpolation")
        {
            const bool usableName = !key.empty() && !BuiltInCurveNamed(key);
            if (!usableName || value.empty() || !document.interpolations.emplace(std::string(key), std::string(value)).second)
                throw std::invalid_argument("An interpolation requires a unique "
                                            "non-reserved name and expression.");
            expressions.emplace(std::string(key), std::make_shared<const InterpolationExpression>(value));
        }
        else if (IsCommandSection(section))
        {
            const auto fields = Split(line, ',');
            if (section == "Sounds" && fields.size() == 3 && fields[2].starts_with("#HitSound "))
            {
                HitSoundChange c;
                c.position = Position(fields[0], fields[1]);
                std::istringstream tokens{std::string(fields[2])};
                std::string command, target, extra;
                tokens >> command >> target >> c.soundIndex;
                const bool knownKey = target == "Don" || target == "Kat";
                const bool wellFormed = command == "#HitSound" && knownKey && !c.soundIndex.empty();
                if (!wellFormed || (tokens >> extra))
                    throw std::invalid_argument("HitSound requires Don/Kat and a table index.");
                c.keyType = target == "Don" ? 1 : 2;
                c.source = {sourcePath, lineNumber, 1};
                document.hitSoundChanges.push_back(std::move(c));
            }
            else
            {
                auto c = ParseCommand(section, fields);
                c.source = {sourcePath, lineNumber, 1};
                document.commands.push_back(std::move(c));
            }
        }
        else
            throw std::invalid_argument("Expected a YME section.");
    }
    catch (const std::exception &error)
    {
        AddDiagnostic(result.diagnostics, sourcePath, lineNumber, error.what());
    }
}
ResolveCurves(document, expressions, result.diagnostics, sourcePath);
for (const auto &c : document.hitSoundChanges)
{
    if (!document.hitSounds.contains(c.soundIndex))
        AddDiagnostic(result.diagnostics, sourcePath, c.source.line, "Undefined hit sound table index.");
}
return result;
}

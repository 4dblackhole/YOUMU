#include "Parsing/Submodules/ParserSupport.h"

ParseResult<MusicDocument> ChartParser::ParseMusic(const std::string_view utf8,
                                                   std::filesystem::path source) const
{
    ParseResult<MusicDocument> result;
    result.document.sourcePath = std::move(source);
    const auto &sourcePath = result.document.sourcePath;
    for (const auto &[lineNumber, rawLine] : EnumerateLines(utf8))
    {
        const std::string_view line = Trim(rawLine);
        if (line.empty() || StartsWithInsensitive(line, "//"))
        {
            continue;
        }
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
        else if (key == "File")
        {
            result.document.audioFile = utf8::PathFromUtf8Lossy(value);
        }
        else if (key == "Romanized Music Name")
            result.document.romanizedName = std::string(value);
        else if (key == "Romanized Artist")
            result.document.romanizedArtist = std::string(value);
        else if (StartsWithInsensitive(key, "Music Name") &&
                 !StartsWithInsensitive(key, "Music Name Count"))
        {
            result.document.names.emplace_back(value);
        }
        else if (StartsWithInsensitive(key, "Artist") &&
                 !StartsWithInsensitive(key, "Artist Count"))
        {
            result.document.artists.emplace_back(value);
            // A number only places the artist; words name its role.
            const std::string_view role = Trim(key.substr(std::string_view("Artist").size()));
            const bool numbered = std::ranges::all_of(role, [](const char c) { return c >= '0' && c <= '9'; });
            result.document.artistRoles.emplace_back(numbered ? std::string_view{} : role);
        }
        else if (key == "Tags")
        {
            for (const std::string_view tag : Split(value, ','))
            {
                result.document.tags.emplace_back(tag);
            }
        }
        else if (key != "Music Name Count" && key != "Artist Count")
            AddDiagnostic(result.diagnostics, sourcePath, lineNumber,
                          "Unknown music field: " + std::string(key), DiagnosticSeverity::Warning);
    }
    return result;
}

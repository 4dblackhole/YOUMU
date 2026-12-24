#pragma once
#include "Model/Submodules/EditError.h"
#include "Parsing/ChartWhitespace.h"
#include "Parsing/ChartParser.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

// Why a chart file could not be read; it becomes the file's diagnostic.
struct FileReadError
{
    std::string message;
};

// A chart file that is missing or cannot be read is an expected outcome: the text, or why there is none.
[[nodiscard]] inline std::variant<std::string, FileReadError> ReadUtf8File(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
    {
        return FileReadError{"Unable to open chart file: " + utf8::PathToUtf8Lossy(path)};
    }
    constexpr std::size_t ReadChunkBytes = 64 * 1024;
    std::string text;
    std::vector<char> buffer(ReadChunkBytes);
    for (;;)
    {
        stream.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = stream.gcount();
        if (count > 0)
            text.append(buffer.data(), static_cast<std::size_t>(count));
        if (stream.eof())
            break;
        if (!stream)
            return FileReadError{"Unable to finish reading chart file."};
    }
    return text;
}

[[nodiscard]] inline std::vector<std::string_view> Split(std::string_view value,
                                                         const char delimiter)
{
    std::vector<std::string_view> result;
    while (true)
    {
        const std::size_t position = value.find(delimiter);
        result.push_back(Trim(value.substr(0, position)));
        if (position == std::string_view::npos)
        {
            break;
        }
        value.remove_prefix(position + 1);
    }
    return result;
}

[[nodiscard]] inline bool StartsWithInsensitive(const std::string_view value,
                                                const std::string_view prefix) noexcept
{
    if (value.size() < prefix.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < prefix.size(); ++index)
    {
        if (std::tolower(static_cast<unsigned char>(value[index])) !=
            std::tolower(static_cast<unsigned char>(prefix[index])))
        {
            return false;
        }
    }
    return true;
}

// The whole trimmed field as an integer of IntegerType; nothing when any of it is not part of the number or the
// number does not fit. Whether the value is usable (a range, a sign) is the caller's check.
template <typename IntegerType>
[[nodiscard]] inline std::optional<IntegerType> ParseInteger(const std::string_view value) noexcept
{
    const std::string_view trimmed = Trim(value);
    IntegerType number{};
    const auto [end, error] =
        std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), number);
    if (error != std::errc{} || end != trimmed.data() + trimmed.size())
    {
        return std::nullopt;
    }
    return number;
}

// Why a file's Version value is refused, naming the format ("YMM") and the versions; nothing when it is `supported`,
// the only version the game reads (FMT-01.23). A file without the field is that version.
[[nodiscard]] inline std::optional<EditError> CheckFormatVersion(const std::string_view format,
                                                                 const std::string_view value, const int supported)
{
    const std::optional<int> version = ParseInteger<int>(value);
    if (!version)
        return EditError{std::string(format) + " Version must be an integer."};
    if (*version != supported)
        return EditError{std::string(format) + " format version " + std::to_string(*version) +
                         " is not supported; this game reads version " + std::to_string(supported) + "."};
    return std::nullopt;
}

// The number strtod reads at the start of a trimmed field, and whether that number is the whole field.
struct DoublePrefix
{
    double value{};
    bool wholeField{};
};

// The longest trimmed field read as a number; strtod needs it NUL-terminated, and a copy on the stack keeps the
// parser free of allocation. A longer field is not a number.
constexpr std::size_t MaximumNumberFieldLength = 1024;

// Nothing when the trimmed field is longer than MaximumNumberFieldLength.
[[nodiscard]] inline std::optional<DoublePrefix> ReadDoublePrefix(const std::string_view value) noexcept
{
    const std::string_view trimmed = Trim(value);
    if (trimmed.size() > MaximumNumberFieldLength)
        return std::nullopt;
    std::array<char, MaximumNumberFieldLength + 1> owned{};
    std::ranges::copy(trimmed, owned.begin());
    char *end = nullptr;
    const double number = std::strtod(owned.data(), &end);
    // An embedded NUL is not the end of the supplied numeric field.
    return DoublePrefix{number, end != owned.data() && end == owned.data() + trimmed.size()};
}

// The whole trimmed field as a number (strtod syntax: sign, exponent, hex, inf, nan); nothing when any of it is
// not part of the number. Whether the value is usable (finite, positive) is the caller's check.
[[nodiscard]] inline std::optional<double> ParseDouble(const std::string_view value) noexcept
{
    const std::optional<DoublePrefix> prefix = ReadDoublePrefix(value);
    if (!prefix || !prefix->wholeField)
    {
        return std::nullopt;
    }
    return prefix->value;
}

[[nodiscard]] inline std::pair<std::string_view, std::string_view> SplitKeyValue(
    const std::string_view line) noexcept
{
    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos)
    {
        return {Trim(line), {}};
    }
    return {Trim(line.substr(0, colon)), Trim(line.substr(colon + 1))};
}

inline void AddDiagnostic(std::vector<Diagnostic> &diagnostics,
                          const std::filesystem::path &source, const std::size_t line,
                          std::string message,
                          const DiagnosticSeverity severity = DiagnosticSeverity::Error)
{
    diagnostics.push_back(
        Diagnostic{severity, SourceLocation{source, line, 1}, std::move(message)});
}

// Opens and reads a chart file once and gives its text to `parse` (text, path); a file that cannot be read is a result
// with that one Error.
template <typename Document, typename Parse>
[[nodiscard]] ParseResult<Document> ParseFile(const std::filesystem::path &path, Parse parse)
{
    auto text = ReadUtf8File(path);
    if (auto *error = std::get_if<FileReadError>(&text))
    {
        ParseResult<Document> result;
        result.document.sourcePath = path;
        AddDiagnostic(result.diagnostics, path, 0, std::move(error->message));
        return result;
    }
    return parse(std::get<std::string>(text), path);
}

[[nodiscard]] inline std::string NormalizeCommand(std::string_view command)
{
    command = Trim(command);
    if (!command.empty() && command.front() == '#')
    {
        command.remove_prefix(1);
    }
    std::string result;
    for (const char character : command)
    {
        if (std::isspace(static_cast<unsigned char>(character)) == 0)
        {
            result.push_back(
                static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
        }
    }
    return result;
}

[[nodiscard]] inline std::vector<std::pair<std::size_t, std::string_view>> EnumerateLines(
    std::string_view text)
{
    if (text.starts_with("\xEF\xBB\xBF"))
        text.remove_prefix(3);
    std::vector<std::pair<std::size_t, std::string_view>> lines;
    std::size_t lineNumber = 1;
    std::size_t begin = 0;
    while (begin <= text.size())
    {
        const std::size_t end = text.find('\n', begin);
        std::string_view line = text.substr(begin, end - begin);
        if (!line.empty() && line.back() == '\r')
        {
            line.remove_suffix(1);
        }
        lines.emplace_back(lineNumber++, line);
        if (end == std::string_view::npos)
        {
            break;
        }
        begin = end + 1;
    }
    return lines;
}

struct ParsedCommand
{
    std::string name;
    std::string_view argument;
};

// A '#command value' field; empty unless whitespace and a value follow a non-empty command name.
[[nodiscard]] inline std::optional<ParsedCommand> ParseCommand(std::string_view value)
{
    value = Trim(value);
    const std::size_t separator = value.find_first_of(" \t");
    if (separator == std::string_view::npos)
    {
        return std::nullopt;
    }

    const std::string_view token = value.substr(0, separator);
    const std::string_view argument = Trim(value.substr(separator));
    if (token.size() <= 1 || token.front() != '#' || argument.empty())
    {
        return std::nullopt;
    }

    ParsedCommand command{NormalizeCommand(token), argument};
    if (command.name.empty())
    {
        return std::nullopt;
    }
    return command;
}

[[nodiscard]] inline bool IsFinite(const double value) noexcept
{
    return std::isfinite(value);
}

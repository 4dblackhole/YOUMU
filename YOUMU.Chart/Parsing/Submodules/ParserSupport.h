#pragma once
#include "Parsing/ChartWhitespace.h"
#include "Parsing/ChartParser.h"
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
#include <vector>

// A chart file that is missing or cannot be read is an expected outcome: it returns false with the reason in
// error (which becomes the file's diagnostic) instead of throwing.
[[nodiscard]] inline bool ReadUtf8File(const std::filesystem::path& path, std::string& text, std::string& error)
{
    text.clear();
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
    {
        const auto utf8 = path.u8string();
        error = "Unable to open chart file: " +
            std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
        return false;
    }
    std::vector<char> buffer(64 * 1024);
    for (;;)
    {
        stream.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = stream.gcount();
        if (count > 0)
            text.append(buffer.data(), static_cast<std::size_t>(count));
        if (stream.eof())
            break;
        if (!stream)
        {
            error = "Unable to finish reading chart file.";
            return false;
        }
    }
    return true;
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

template <typename IntegerType>
[[nodiscard]] inline bool ParseInteger(const std::string_view value,
                                       IntegerType &output) noexcept
{
    const std::string_view trimmed = Trim(value);
    const auto [end, error] =
        std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), output);
    return error == std::errc{} && end == trimmed.data() + trimmed.size();
}

[[nodiscard]] inline bool ParseDouble(const std::string_view value, double &output) noexcept
{
    try
    {
        const std::string owned(Trim(value));
        char *end = nullptr;
        output = std::strtod(owned.c_str(), &end);
        // An embedded NUL is not the end of the supplied numeric field.
        return end != owned.c_str() && end == owned.c_str() + owned.size();
    }
    catch (const std::exception &)
    {
        // Keep the failure-return contract if the temporary string cannot be allocated.
        return false;
    }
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

// The number strtod reads at the start of a trimmed field, and whether that number is the whole field.
struct DoublePrefix
{
    double value{};
    bool wholeField{};
};

// Nothing when the temporary string cannot be allocated.
[[nodiscard]] inline std::optional<DoublePrefix> ReadDoublePrefix(const std::string_view value) noexcept
{
    try
    {
        const std::string owned(Trim(value));
        char *end = nullptr;
        const double number = std::strtod(owned.c_str(), &end);
        // An embedded NUL is not the end of the supplied numeric field.
        return DoublePrefix{number, end != owned.c_str() && end == owned.c_str() + owned.size()};
    }
    catch (const std::exception &)
    {
        // Keep the noexcept contract if the temporary string cannot be allocated.
        return std::nullopt;
    }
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

[[nodiscard]] inline std::filesystem::path PathFromUtf8(const std::string_view value)
{
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t *>(value.data()), value.size()));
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

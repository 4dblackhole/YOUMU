#include "JsonReader.h"
#include <Windows.h>
#include <charconv>
#include <cmath>
#include <limits>
#include <optional>

namespace
{
    constexpr unsigned SkipDepthLimit = 32;
    constexpr std::size_t HexDigits = 4;
    constexpr std::uint32_t HighSurrogateFirst = 0xD800, HighSurrogateLast = 0xDBFF;
    constexpr std::uint32_t LowSurrogateFirst = 0xDC00, LowSurrogateLast = 0xDFFF;
    constexpr std::uint32_t SupplementaryFirst = 0x10000;
    constexpr unsigned SurrogateBits = 10;

    // The character a one-letter escape stands for; nothing for \u (read apart) or an unknown escape.
    std::optional<char> SimpleEscape(const char escape) noexcept
    {
        constexpr std::string_view Letters = "\"\\/bfnrt";
        constexpr std::string_view Characters = "\"\\/\b\f\n\r\t";
        const auto at = Letters.find(escape);
        if (at == std::string_view::npos)
            return std::nullopt;
        return Characters[at];
    }
    void AppendUtf8(std::string &out, const std::uint32_t code)
    {
        if (code < 0x80)
        {
            out.push_back(static_cast<char>(code));
            return;
        }
        const unsigned groups = code < 0x800 ? 1U : code < SupplementaryFirst ? 2U : 3U;
        out.push_back(static_cast<char>((groups == 1 ? 0xC0U : groups == 2 ? 0xE0U : 0xF0U) | (code >> (groups * 6))));
        for (unsigned n = groups; n > 0; --n)
            out.push_back(static_cast<char>(0x80U | ((code >> ((n - 1) * 6)) & 0x3FU)));
    }
    bool IsUtf8(const std::string &text) noexcept
    {
        if (text.empty())
            return true;
        if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            return false;
        return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr,
                                   0) != 0;
    }
    bool IsDigit(const char value) noexcept
    {
        return value >= '0' && value <= '9';
    }
} // namespace

void JsonReader::Fail() noexcept
{
    failed_ = true;
    input_ = {};
}

void JsonReader::Whitespace() noexcept
{
    const auto end = input_.find_first_not_of(" \t\r\n");
    input_.remove_prefix(end == std::string_view::npos ? input_.size() : end);
}

bool JsonReader::Take(const char value) noexcept
{
    Whitespace();
    if (input_.empty() || input_.front() != value)
        return false;
    input_.remove_prefix(1);
    return true;
}

void JsonReader::Require(const char value) noexcept
{
    if (!Take(value))
        Fail();
}

void JsonReader::End()
{
    Whitespace();
    if (!input_.empty())
        Fail();
}

void JsonReader::Literal(const std::string_view word)
{
    Whitespace();
    if (!input_.starts_with(word))
    {
        Fail();
        return;
    }
    input_.remove_prefix(word.size());
}

std::uint32_t JsonReader::Hex()
{
    std::uint32_t result{};
    const auto parsed = std::from_chars(input_.data(), input_.data() + (std::min)(input_.size(), HexDigits), result, 16);
    if (input_.size() < HexDigits || parsed.ec != std::errc{} || parsed.ptr != input_.data() + HexDigits)
    {
        Fail();
        return 0;
    }
    input_.remove_prefix(HexDigits);
    return result;
}

std::string JsonReader::String()
{
    Require('"');
    std::string out;
    while (!input_.empty())
    {
        const auto value = static_cast<unsigned char>(input_.front());
        input_.remove_prefix(1);
        if (value == '"')
        {
            if (!IsUtf8(out))
                Fail();
            return failed_ ? std::string{} : out;
        }
        if (value < 0x20)
            break;
        if (value != '\\')
        {
            out.push_back(static_cast<char>(value));
            continue;
        }
        if (input_.empty())
            break;
        const auto escape = input_.front();
        input_.remove_prefix(1);
        if (const auto simple = SimpleEscape(escape))
        {
            out.push_back(*simple);
            continue;
        }
        if (escape != 'u')
            break;
        auto code = Hex();
        if (code >= LowSurrogateFirst && code <= LowSurrogateLast)
            break;
        if (code >= HighSurrogateFirst && code <= HighSurrogateLast)
        {
            if (!input_.starts_with("\\u"))
                break;
            input_.remove_prefix(2);
            const auto low = Hex();
            if (low < LowSurrogateFirst || low > LowSurrogateLast)
                break;
            code = SupplementaryFirst + ((code - HighSurrogateFirst) << SurrogateBits) + low - LowSurrogateFirst;
        }
        AppendUtf8(out, code);
    }
    // A control character, a bad escape or the end of the text before the closing quote.
    Fail();
    return {};
}

std::uint64_t JsonReader::Unsigned()
{
    Whitespace();
    std::size_t length{};
    while (length < input_.size() && IsDigit(input_[length]))
        ++length;
    std::uint64_t result{};
    const auto parsed = std::from_chars(input_.data(), input_.data() + length, result);
    const bool leadingZero = length > 1 && input_.front() == '0';
    if (length == 0 || leadingZero || parsed.ec != std::errc{})
    {
        Fail();
        return 0;
    }
    input_.remove_prefix(length);
    return result;
}

void JsonReader::SkipNumber()
{
    Whitespace();
    const auto value = input_.substr(0, input_.find_first_of(" \t\r\n,}]"));
    std::size_t index = !value.empty() && value.front() == '-' ? 1 : 0;
    const auto digit = [&](const std::size_t at) { return at < value.size() && IsDigit(value[at]); };
    if (!digit(index))
    {
        Fail();
        return;
    }
    if (value[index] == '0')
        ++index;
    else
        while (digit(index))
            ++index;
    if (index < value.size() && value[index] == '.')
    {
        if (!digit(++index))
        {
            Fail();
            return;
        }
        while (digit(index))
            ++index;
    }
    if (index < value.size() && (value[index] == 'e' || value[index] == 'E'))
    {
        ++index;
        if (index < value.size() && (value[index] == '+' || value[index] == '-'))
            ++index;
        if (!digit(index))
        {
            Fail();
            return;
        }
        while (digit(index))
            ++index;
    }
    double number{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
    const bool whole = parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size();
    if (index != value.size() || !whole || !std::isfinite(number))
    {
        Fail();
        return;
    }
    input_.remove_prefix(value.size());
}

void JsonReader::Skip()
{
    SkipValue(0);
}

void JsonReader::SkipValue(const unsigned depth)
{
    Whitespace();
    if (depth >= SkipDepthLimit || input_.empty())
    {
        Fail();
        return;
    }
    // The first character picks the value's grammar.
    const char first = input_.front();
    if (first == '{')
        Object([&](const std::string &) { SkipValue(depth + 1); });
    else if (first == '[')
        Array([&] { SkipValue(depth + 1); });
    else if (first == '"')
        static_cast<void>(String());
    else if (first == 't')
        Literal("true");
    else if (first == 'f')
        Literal("false");
    else if (first == 'n')
        Literal("null");
    else
        SkipNumber();
}

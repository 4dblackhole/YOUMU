#pragma once
// UTF-8 text <-> UTF-16 (wchar_t on Windows) and file paths, with the standard library only.
//
// The conversions follow the Win32 ones (MultiByteToWideChar / WideCharToMultiByte with CP_UTF8) exactly, including where an
// invalid part ends, so a text converts the same as before; Tests/Presentation/Utf8Tests.cpp compares both on every
// short byte sequence of the interesting bytes plus random text.
//   - strict (ToWide, ToUtf8): nothing for text that is not valid UTF-8 (UTF-16 with a surrogate that lacks its pair).
//   - lossy (ToWideLossy, ToUtf8Lossy): each invalid part becomes U+FFFD.
// A path in a message or a file is UTF-8 with the lossy conversion: a file name may hold a lone surrogate, and
// path::u8string() would throw on it.
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

static_assert(sizeof(wchar_t) == 2, "wchar_t text is UTF-16 on Windows");

namespace utf8
{
    inline constexpr char32_t Replacement = 0xFFFD;

    namespace detail
    {
        // One scalar value from text at index, advancing it. valid=false: a maximal invalid subpart was consumed.
        struct Decoded { char32_t value; bool valid; };
        [[nodiscard]] constexpr Decoded Next(const std::string_view text, std::size_t &index) noexcept
        {
            const auto byte = [&](std::size_t at) { return static_cast<unsigned char>(text[at]); };
            const unsigned char lead = byte(index++);
            if (lead < 0x80)
                return {lead, true};
            // Needed continuation bytes, the lead's payload bits, and the allowed range of the first continuation.
            int need = 0;
            char32_t value = 0;
            unsigned char low = 0x80, high = 0xBF;
            if (lead >= 0xC2 && lead <= 0xDF) { need = 1; value = lead & 0x1F; }
            else if (lead >= 0xE0 && lead <= 0xEF)
            {
                need = 2; value = lead & 0x0F;
                if (lead == 0xE0) low = 0xA0;
                if (lead == 0xED) high = 0x9F;
            }
            else if (lead >= 0xF0 && lead <= 0xF4)
            {
                need = 3; value = lead & 0x07;
                if (lead == 0xF0) low = 0x90;
                if (lead == 0xF4) high = 0x8F;
            }
            else
                return {Replacement, false};
            for (int i = 0; i < need; ++i)
            {
                if (index >= text.size())
                    return {Replacement, false};
                const unsigned char next = byte(index);
                if (next < low || next > high)
                {
                    // Windows takes the lead and a continuation byte that is out of its range (E0 80, ED A0,
                    // F0 80, F4 90 ...) as one invalid part, and any other byte as the start of the next part.
                    if (i == 0 && next >= 0x80 && next <= 0xBF)
                        ++index;
                    return {Replacement, false};
                }
                low = 0x80; high = 0xBF;
                value = (value << 6) | (next & 0x3F);
                ++index;
            }
            return {value, true};
        }

        inline void AppendUtf16(std::wstring &out, const char32_t value)
        {
            if (value < 0x10000)
            {
                out.push_back(static_cast<wchar_t>(value));
                return;
            }
            const char32_t shifted = value - 0x10000;
            out.push_back(static_cast<wchar_t>(0xD800 + (shifted >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + (shifted & 0x3FF)));
        }

        inline void AppendUtf8(std::string &out, const char32_t value)
        {
            if (value < 0x80)
                out.push_back(static_cast<char>(value));
            else if (value < 0x800)
            {
                out.push_back(static_cast<char>(0xC0 | (value >> 6)));
                out.push_back(static_cast<char>(0x80 | (value & 0x3F)));
            }
            else if (value < 0x10000)
            {
                out.push_back(static_cast<char>(0xE0 | (value >> 12)));
                out.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (value & 0x3F)));
            }
            else
            {
                out.push_back(static_cast<char>(0xF0 | (value >> 18)));
                out.push_back(static_cast<char>(0x80 | ((value >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (value & 0x3F)));
            }
        }

        // Next scalar of UTF-16 text; valid=false for a surrogate without its pair.
        [[nodiscard]] constexpr Decoded NextUtf16(const std::wstring_view text, std::size_t &index) noexcept
        {
            const char32_t unit = static_cast<char16_t>(text[index++]);
            if (unit < 0xD800 || unit > 0xDFFF)
                return {unit, true};
            if (unit >= 0xDC00 || index >= text.size())
                return {Replacement, false};
            const char32_t second = static_cast<char16_t>(text[index]);
            if (second < 0xDC00 || second > 0xDFFF)
                return {Replacement, false};
            ++index;
            return {0x10000 + ((unit - 0xD800) << 10) + (second - 0xDC00), true};
        }
    }

    // Strict: nothing for text that is not valid UTF-8.
    [[nodiscard]] inline std::optional<std::wstring> ToWide(const std::string_view text)
    {
        std::wstring out;
        out.reserve(text.size());
        for (std::size_t index = 0; index < text.size();)
        {
            const auto decoded = detail::Next(text, index);
            if (!decoded.valid)
                return std::nullopt;
            detail::AppendUtf16(out, decoded.value);
        }
        return out;
    }
    // Whether the text is valid UTF-8 (ToWide would give a value), without making the UTF-16 text.
    [[nodiscard]] inline bool IsValid(const std::string_view text) noexcept
    {
        for (std::size_t index = 0; index < text.size();)
            if (!detail::Next(text, index).valid)
                return false;
        return true;
    }
    // Each invalid part becomes U+FFFD.
    [[nodiscard]] inline std::wstring ToWideLossy(const std::string_view text)
    {
        std::wstring out;
        out.reserve(text.size());
        for (std::size_t index = 0; index < text.size();)
            detail::AppendUtf16(out, detail::Next(text, index).value);
        return out;
    }
    [[nodiscard]] inline std::wstring ToWideOr(const std::string_view text, const std::wstring_view standIn)
    {
        if (auto wide = ToWide(text))
            return std::move(*wide);
        return std::wstring(standIn);
    }
    // Strict: nothing for UTF-16 with a surrogate that lacks its pair.
    [[nodiscard]] inline std::optional<std::string> ToUtf8(const std::wstring_view text)
    {
        std::string out;
        out.reserve(text.size());
        for (std::size_t index = 0; index < text.size();)
        {
            const auto decoded = detail::NextUtf16(text, index);
            if (!decoded.valid)
                return std::nullopt;
            detail::AppendUtf8(out, decoded.value);
        }
        return out;
    }
    [[nodiscard]] inline std::string ToUtf8Lossy(const std::wstring_view text)
    {
        std::string out;
        out.reserve(text.size());
        for (std::size_t index = 0; index < text.size();)
            detail::AppendUtf8(out, detail::NextUtf16(text, index).value);
        return out;
    }

    // The path of a UTF-8 text (a name in a chart, a file); nothing for text that is not valid UTF-8.
    [[nodiscard]] inline std::optional<std::filesystem::path> PathFromUtf8(const std::string_view text)
    {
        auto wide = ToWide(text);
        if (!wide)
            return std::nullopt;
        return std::filesystem::path(std::move(*wide));
    }
    // The same; each invalid part becomes U+FFFD.
    [[nodiscard]] inline std::filesystem::path PathFromUtf8Lossy(const std::string_view text)
    {
        return std::filesystem::path(ToWideLossy(text));
    }
    // The path as UTF-8 text with '/' separators, for a file's contents; nothing for a name with a lone surrogate.
    [[nodiscard]] inline std::optional<std::string> GenericPathToUtf8(const std::filesystem::path &path)
    {
        return ToUtf8(path.generic_wstring());
    }
    // The path as UTF-8 text with '/' separators, for messages.
    [[nodiscard]] inline std::string GenericPathToUtf8Lossy(const std::filesystem::path &path)
    {
        return ToUtf8Lossy(path.generic_wstring());
    }
    // The path as UTF-8 text with its own separators, for messages.
    [[nodiscard]] inline std::string PathToUtf8Lossy(const std::filesystem::path &path)
    {
        return ToUtf8Lossy(path.native());
    }
}

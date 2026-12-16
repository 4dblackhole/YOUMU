#pragma once
#include <Windows.h>

#include <climits>
#include <optional>
#include <string>
#include <string_view>

// Text from outside (a chart, a database, a file) as UTF-16 for the screen.
namespace utf8_text
{
    // The text in the code page, or nothing when a UTF-8 text is not valid UTF-8 (or any text is too long to convert).
    // An empty text is an empty result.
    [[nodiscard]] inline std::optional<std::wstring> ToWide(const std::string_view text, const UINT codePage = CP_UTF8)
    {
        if (text.empty())
            return std::wstring{};
        if (text.size() > static_cast<std::size_t>(INT_MAX))
            return std::nullopt;
        const DWORD flags = codePage == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0;
        const int size = static_cast<int>(text.size());
        const int length = MultiByteToWideChar(codePage, flags, text.data(), size, nullptr, 0);
        if (length <= 0)
            return std::nullopt;
        std::wstring result(static_cast<std::size_t>(length), L'\0');
        if (MultiByteToWideChar(codePage, flags, text.data(), size, result.data(), length) != length)
            return std::nullopt;
        return result;
    }

    // The same, with a stand-in text for what cannot be converted.
    [[nodiscard]] inline std::wstring ToWideOr(const std::string_view text, const std::wstring_view invalid)
    {
        if (auto wide = ToWide(text))
            return std::move(*wide);
        return std::wstring(invalid);
    }
}

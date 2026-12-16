#pragma once
#include "Utf8/Utf8.h"
#include <Windows.h>

#include <climits>
#include <optional>
#include <string>
#include <string_view>

// Text from outside (a chart, a database, a standard library error) as UTF-16 for the screen.
namespace utf8_text
{
    // The text in the system code page, or nothing when it is too long to convert.
    [[nodiscard]] inline std::optional<std::wstring> FromSystemCodePage(const std::string_view text)
    {
        if (text.empty())
            return std::wstring{};
        if (text.size() > static_cast<std::size_t>(INT_MAX))
            return std::nullopt;
        const int size = static_cast<int>(text.size());
        const int length = MultiByteToWideChar(CP_ACP, 0, text.data(), size, nullptr, 0);
        if (length <= 0)
            return std::nullopt;
        std::wstring result(static_cast<std::size_t>(length), L'\0');
        if (MultiByteToWideChar(CP_ACP, 0, text.data(), size, result.data(), length) != length)
            return std::nullopt;
        return result;
    }

    // UTF-8 text for the screen. A text that is not valid UTF-8 is read in the system code page (a standard library
    // error message may use it); what that cannot read shows as "?".
    [[nodiscard]] inline std::wstring ToDisplay(const std::string_view text)
    {
        if (auto wide = utf8::ToWide(text))
            return std::move(*wide);
        return FromSystemCodePage(text).value_or(L"?");
    }
}

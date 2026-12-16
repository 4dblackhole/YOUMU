#include "App/FileAccess.h"
#include <Windows.h>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <limits>

std::string Utf8Text(const std::wstring_view text)
{
    if (text.empty() || text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return {};
    const auto size = static_cast<int>(text.size());
    const int count = WideCharToMultiByte(CP_UTF8, 0, text.data(), size, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>((std::max)(count, 0)), '\0');
    if (count > 0)
        WideCharToMultiByte(CP_UTF8, 0, text.data(), size, result.data(), count, nullptr, nullptr);
    return result;
}

std::string Utf8Path(const std::filesystem::path &path)
{
    // generic_wstring only swaps the separators; generic_u8string would throw on a lone surrogate in a file name.
    return Utf8Text(path.generic_wstring());
}

std::string FileSystemProblem(const std::error_code &error, const std::filesystem::path &path)
{
    return "File system error " + std::to_string(error.value()) + ": " + Utf8Path(path);
}

std::optional<std::string> ReadWholeFile(const std::filesystem::path &path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return std::nullopt;
    std::string bytes{std::istreambuf_iterator<char>{file}, {}};
    if (file.bad())
        return std::nullopt;
    return bytes;
}

#include "OsuChartFile.h"
#include "ChartHash.h"
#include "Parsing/Submodules/ParserSupport.h"
#include <algorithm>
#include <cwctype>
#include <string_view>
#include <utility>

bool IsOsuChartFile(const std::filesystem::path &path)
{
    constexpr std::wstring_view Extension = L".osu";
    const auto extension = path.extension().wstring();
    return std::ranges::equal(extension, Extension, {}, [](const wchar_t ch) { return std::towlower(ch); });
}

std::variant<OsuChartText, Diagnostic> ReadOsuChartFile(const std::filesystem::path &path)
{
    auto read = ReadUtf8File(path);
    if (auto *const failed = std::get_if<FileReadError>(&read))
        return Diagnostic{DiagnosticSeverity::Error, {path, 1, 1}, std::move(failed->message)};
    OsuChartText file{.text = std::get<std::string>(std::move(read)), .chartHash = {}};
    file.chartHash = ChartBytesHash(file.text);
    return file;
}

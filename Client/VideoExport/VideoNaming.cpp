#include "VideoExport/VideoNaming.h"

#include "Catalog/SongLayout.h"
#include "Utf8/Utf8.h"

#include <format>
#include <system_error>

namespace
{
    // Each part is cut here, so the whole name stays below the 255 characters a file name can have.
    constexpr std::size_t MaximumPartLength = 80;

    [[nodiscard]] bool IsHighSurrogate(const wchar_t character) noexcept
    {
        return character >= 0xD800 && character <= 0xDBFF;
    }

    [[nodiscard]] std::wstring NamePart(const std::wstring_view text)
    {
        std::wstring part = utf8::ToWideLossy(SongLayout::NamePart(utf8::ToUtf8Lossy(text)));
        if (part.size() <= MaximumPartLength)
            return part;
        part.resize(MaximumPartLength);
        // Not half of a surrogate pair at the end.
        if (IsHighSurrogate(part.back()))
            part.pop_back();
        return part;
    }
} // namespace

std::wstring VideoFileName(const std::wstring_view song, const std::wstring_view chart, const ScreenshotTime &time,
                           const std::uint32_t sequence)
{
    std::wstring name = std::format(L"{} - {} {:04}-{:02}-{:02}_{:02}-{:02}-{:02}", NamePart(song), NamePart(chart),
                                    time.year, time.month, time.day, time.hour, time.minute, time.second);
    if (sequence > 1)
        name += std::format(L"_{}", sequence);
    return name + L".mp4";
}

std::filesystem::path NextVideoPath(const std::filesystem::path &folder, const std::wstring_view song,
                                    const std::wstring_view chart, const ScreenshotTime &time)
{
    // A path that cannot be checked counts as free: the export then reports why the folder cannot be written.
    std::error_code error;
    std::uint32_t sequence = 1;
    std::filesystem::path path = folder / VideoFileName(song, chart, time, sequence);
    while (std::filesystem::exists(path, error))
        path = folder / VideoFileName(song, chart, time, ++sequence);
    return path;
}

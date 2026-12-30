#include "LocalOffsetStore.h"
#include "Catalog/ChartHash.h"
#include "Utf8/Utf8.h"
#include "Utility/SharedFile.h"

#include <Windows.h>

#include <algorithm>
#include <charconv>
#include <cwctype>
#include <map>
#include <memory>
#include <ranges>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    constexpr std::string_view VersionPrefix = "chart:";
    constexpr char VersionEnd = '|';

    struct Offset
    {
        std::int32_t milliseconds{};
        std::string version; // Of the chart seen at the path last; empty when none was.
        friend bool operator==(const Offset &, const Offset &) = default;
    };
    using Offsets = std::map<std::string, Offset>; // By path key.

    std::string PatternKey(const std::filesystem::path &pattern)
    {
        std::error_code error;
        auto normalized = std::filesystem::weakly_canonical(pattern, error);
        if (error)
            normalized = std::filesystem::absolute(pattern, error);
        auto wide = normalized.lexically_normal().generic_wstring();
        for (auto &ch : wide)
            ch = static_cast<wchar_t>(std::towlower(ch));
        return utf8::ToUtf8Lossy(wide);
    }

    // `chart:<version>|<path>` as the version and the path; nothing for another key.
    std::optional<std::pair<std::string_view, std::string_view>> VersionLine(std::string_view key)
    {
        if (!key.starts_with(VersionPrefix))
            return std::nullopt;
        key.remove_prefix(VersionPrefix.size());
        const auto end = key.find(VersionEnd);
        if (end == std::string_view::npos || !IsChartHash(key.substr(0, end)))
            return std::nullopt;
        return std::pair{key.substr(0, end), key.substr(end + 1)};
    }

    // No offsets when there is no file; nothing when there is one that cannot be read, so that it is not replaced.
    std::optional<Offsets> Read(const std::filesystem::path &file)
    {
        Offsets offsets;
        const auto text = ReadWholeFile(file);
        std::error_code error;
        if (!text && !std::filesystem::exists(file, error) && !error)
            return offsets;
        if (!text)
            return std::nullopt;
        std::map<std::string, std::string> versions; // By path key.
        std::istringstream stream(*text);
        std::string line;
        while (std::getline(stream, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            const auto tab = line.find('\t');
            if (tab == std::string::npos || tab + 1 == line.size())
                continue;
            std::int32_t value{};
            const auto [end, result] = std::from_chars(line.data(), line.data() + tab, value);
            if (result != std::errc{} || end != line.data() + tab)
                continue; // A damaged line is skipped; the other patterns keep their offsets.
            const auto key = std::string_view(line).substr(tab + 1);
            if (const auto version = VersionLine(key))
                versions.insert_or_assign(std::string(version->second), std::string(version->first));
            else
                offsets[std::string(key)].milliseconds =
                    std::clamp(value, -LocalOffsetStore::Limit, LocalOffsetStore::Limit);
        }
        // A version without an offset is one an earlier build set to zero.
        for (auto &[path, version] : versions)
            if (const auto found = offsets.find(path); found != offsets.end())
                found->second.version = std::move(version);
        return offsets;
    }

    std::optional<std::string> Write(const std::filesystem::path &file, const Offsets &offsets)
    {
        std::ostringstream text;
        for (const auto &[path, offset] : offsets)
        {
            if (offset.milliseconds == 0)
                continue;
            text << offset.milliseconds << '\t' << path << "\r\n";
            if (!offset.version.empty())
                text << 0 << '\t' << VersionPrefix << offset.version << VersionEnd << path << "\r\n";
        }
        std::error_code status;
        std::filesystem::create_directories(file.parent_path(), status);
        if (const auto failure = ReplaceWholeFile(file, {text.view()}))
            return "Cannot " + std::string(failure->step) + " the local offset file.";
        return std::nullopt;
    }

    constexpr std::string_view Unreadable = "Cannot read the local offset file.";

    // The offset another path's chart of this version has; none for an unknown version.
    std::optional<std::int32_t> OffsetOfVersion(const Offsets &offsets, const std::string_view version)
    {
        if (version.empty())
            return std::nullopt;
        const auto found = std::ranges::find(offsets, version, [](const auto &entry) -> std::string_view
                                             { return entry.second.version; });
        return found == offsets.end() ? std::nullopt : std::optional{found->second.milliseconds};
    }

    // Held from reading the file to replacing it: the scan's worker and the play Scene both change it, and so may
    // another game started from the same folder. A failed or abandoned wait goes on without it; the file is replaced
    // whole either way.
    class FileChange final
    {
      public:
        FileChange() : mutex_(CreateMutexW(nullptr, FALSE, L"Local\\YOUMU.LocalOffsets"), &CloseHandle)
        {
            const DWORD waited = mutex_ ? WaitForSingleObject(mutex_.get(), INFINITE) : WAIT_FAILED;
            owned_ = waited == WAIT_OBJECT_0 || waited == WAIT_ABANDONED;
        }
        ~FileChange()
        {
            if (owned_)
                ReleaseMutex(mutex_.get());
        }
        FileChange(const FileChange &) = delete;
        FileChange &operator=(const FileChange &) = delete;

      private:
        std::unique_ptr<std::remove_pointer_t<HANDLE>, decltype(&CloseHandle)> mutex_;
        bool owned_{};
    };
} // namespace

std::int32_t LocalOffsetStore::Get(const ChartSighting &chart) const
{
    if (file_.empty() || chart.pattern.empty())
        return 0;
    const auto offsets = Read(file_).value_or(Offsets{});
    const auto found = offsets.find(PatternKey(chart.pattern));
    return found == offsets.end() ? OffsetOfVersion(offsets, chart.version).value_or(0) : found->second.milliseconds;
}

std::optional<std::string> LocalOffsetStore::Set(const ChartSighting &chart, const std::int32_t milliseconds) const
{
    if (file_.empty() || chart.pattern.empty())
        return "No local offset file or pattern.";
    const auto key = PatternKey(chart.pattern);
    const FileChange change;
    auto read = Read(file_);
    if (!read)
        return std::string(Unreadable);
    auto &offsets = *read;
    const auto clamped = std::clamp(milliseconds, -Limit, Limit);
    auto &own = offsets[key];
    own.milliseconds = clamped;
    if (!chart.version.empty())
        own.version = chart.version;
    for (auto &offset : offsets | std::views::values)
        if (!own.version.empty() && offset.version == own.version)
            offset.milliseconds = clamped;
    return Write(file_, offsets);
}

std::optional<std::string> LocalOffsetStore::See(const std::span<const ChartSighting> sightings) const
{
    if (file_.empty())
        return std::nullopt;
    if (const auto offsets = Read(file_); offsets && offsets->empty())
        return std::nullopt;
    // The keys are made before the file is held: each asks the file system.
    std::vector<std::pair<std::string, std::string_view>> seen;
    seen.reserve(sightings.size());
    for (const auto &sighting : sightings)
        if (!sighting.version.empty())
            seen.emplace_back(PatternKey(sighting.pattern), sighting.version);
    const FileChange change;
    const auto read = Read(file_);
    if (!read)
        return std::string(Unreadable);
    const auto &before = *read;
    auto offsets = before;
    for (const auto &[key, version] : seen)
        if (const auto found = offsets.find(key); found != offsets.end())
            found->second.version = version;
    // Looked up as the file had them: a chart edited and copied since still gives its offset to the copy.
    for (const auto &[key, version] : seen)
    {
        if (offsets.contains(key))
            continue;
        const auto elsewhere = OffsetOfVersion(offsets, version);
        if (const auto offset = elsewhere ? elsewhere : OffsetOfVersion(before, version))
            offsets.emplace(key, Offset{*offset, std::string(version)});
    }
    return offsets == before ? std::nullopt : Write(file_, offsets);
}

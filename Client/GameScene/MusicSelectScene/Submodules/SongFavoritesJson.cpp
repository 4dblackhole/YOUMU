#include "SongFavoritesJson.h"
#include "Catalog/ChartHash.h"
#include "JsonReader.h"
#include <Windows.h>
#include <limits>
#include <set>

namespace
{
    constexpr std::string_view CollectionFormat = "YOUMU collection";
    constexpr std::string_view ByteOrderMark = "\xEF\xBB\xBF";
    constexpr std::uint64_t FormatVersion = 1;

    std::optional<std::wstring> Wide(const std::string_view text)
    {
        if (text.empty()) return std::wstring{};
        if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return std::nullopt;
        const auto size = static_cast<int>(text.size());
        const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
        if (count == 0) return std::nullopt;
        std::wstring result(static_cast<std::size_t>(count), L'\0');
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, result.data(), count)) return std::nullopt;
        return result;
    }
    // Strict: a lone surrogate cannot be written.
    std::optional<std::string> Utf8(const std::wstring_view text)
    {
        if (text.empty()) return std::string{};
        if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return std::nullopt;
        const auto size = static_cast<int>(text.size());
        const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), size, nullptr, 0, nullptr, nullptr);
        if (count == 0) return std::nullopt;
        std::string result(static_cast<std::size_t>(count), '\0');
        if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), size, result.data(), count, nullptr, nullptr))
            return std::nullopt;
        return result;
    }
    // The chart hash in lowercase, or nothing when the text is not one.
    std::optional<std::string> LowerHash(const std::string_view text)
    {
        std::string hash;
        for (const char ch : text)
        {
            if (static_cast<unsigned char>(ch) > 127) return std::nullopt;
            hash.push_back(static_cast<char>(ch >= 'A' && ch <= 'F' ? ch - 'A' + 'a' : ch));
        }
        if (!IsChartHash(hash)) return std::nullopt;
        return hash;
    }
    // Collection files may start with a UTF-8 byte order mark.
    JsonReader CollectionReader(std::string_view source)
    {
        if (source.starts_with(ByteOrderMark)) source.remove_prefix(ByteOrderMark.size());
        return JsonReader(source);
    }
    std::wstring WideString(JsonReader &in)
    {
        auto text = Wide(in.String());
        if (!text) in.Fail();
        return text ? std::move(*text) : std::wstring{};
    }
    // A collection name read from a file; a name the game would refuse means a damaged file.
    std::wstring FolderName(JsonReader &in)
    {
        auto checked = SongFavoritesValues::CheckFolderName(WideString(in));
        auto *name = std::get_if<std::wstring>(&checked);
        if (!name) in.Fail();
        return name ? std::move(*name) : std::wstring{};
    }
    std::string Quote(const std::string_view utf8)
    {
        std::string result{"\""};
        constexpr char hex[] = "0123456789abcdef";
        for (const unsigned char ch : utf8)
        {
            if (ch == '"' || ch == '\\') { result.push_back('\\'); result.push_back(static_cast<char>(ch)); }
            else if (ch < 32) { result += "\\u00"; result.push_back(hex[ch >> 4]); result.push_back(hex[ch & 15]); }
            else result.push_back(static_cast<char>(ch));
        }
        return result + '"';
    }
    std::pair<std::string, SongCollectionChart> ReadChart(JsonReader &in)
    {
        std::string hash;
        SongCollectionChart label;
        in.Object([&](const std::string &key)
        {
            if (key == "sha256")
            {
                auto lower = LowerHash(in.String());
                if (!lower) in.Fail();
                hash = lower.value_or(std::string{});
            }
            else if (key == "title") label.title = WideString(in);
            else if (key == "artist") label.artist = WideString(in);
            else if (key == "pattern") label.pattern = WideString(in);
            else in.Fail();
        });
        if (hash.empty()) in.Fail();
        return {std::move(hash), std::move(label)};
    }
    // Members of a file that must all be there, one bit each; the reader already refused one given twice.
    constexpr unsigned FormatMember = 1, VersionMember = 2, NameMember = 4, ChartsMember = 8;
    constexpr unsigned AllCollectionMembers = FormatMember | VersionMember | NameMember | ChartsMember;
    constexpr unsigned LegacyVersion = 1, LegacyNextId = 2, LegacyFolders = 4;
    constexpr unsigned AllLegacyMembers = LegacyVersion | LegacyNextId | LegacyFolders;
    constexpr unsigned LegacyFolderId = 1, LegacyFolderName = 2, LegacyFolderPatterns = 4;
    constexpr unsigned AllLegacyFolderMembers = LegacyFolderId | LegacyFolderName | LegacyFolderPatterns;
} // namespace

bool IsValidSongCollection(const SongFavoriteFolder &collection)
{
    const auto checked = SongFavoritesValues::CheckFolderName(collection.name);
    const auto *name = std::get_if<std::wstring>(&checked);
    if (!name || *name != collection.name || !Utf8(collection.name)) return false;
    for (const auto &[hash, label] : collection.charts)
    {
        if (LowerHash(hash) != hash) return false;
        for (const auto *text : {&label.title, &label.artist, &label.pattern})
            if (!Utf8(*text)) return false;
    }
    return true;
}

bool AreValidSongFavorites(const SongFavoritesValues &values)
{
    if (values.nextId == 0) return false;
    std::set<std::uint64_t> ids;
    for (std::size_t i = 0; i < values.folders.size(); ++i)
    {
        const auto &folder = values.folders[i];
        if (folder.id == 0 || folder.id >= values.nextId) return false;
        if (!ids.insert(folder.id).second || !IsValidSongCollection(folder)) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (SongFavoritesValues::SameName(values.folders[j].name, folder.name)) return false;
    }
    return true;
}

std::optional<SongFavoriteFolder> ReadSongCollectionJson(const std::string_view source)
{
    auto in = CollectionReader(source);
    SongFavoriteFolder collection;
    unsigned members{};
    in.Object([&](const std::string &key)
    {
        if (key == "format") { members |= FormatMember; if (in.String() != CollectionFormat) in.Fail(); }
        else if (key == "version") { members |= VersionMember; if (in.Unsigned() != FormatVersion) in.Fail(); }
        else if (key == "name") { members |= NameMember; collection.name = FolderName(in); }
        else if (key == "charts")
        {
            members |= ChartsMember;
            in.Array([&]
            {
                auto [hash, label] = ReadChart(in);
                // A chart listed twice keeps the first label that says something.
                auto &kept = collection.charts[hash];
                if (kept == SongCollectionChart{}) kept = std::move(label);
            });
        }
        else in.Fail();
    });
    in.End();
    if (in.Failed() || members != AllCollectionMembers || !IsValidSongCollection(collection)) return std::nullopt;
    return collection;
}

std::optional<std::string> WriteSongCollectionJson(const SongFavoriteFolder &collection)
{
    if (!IsValidSongCollection(collection)) return std::nullopt;
    // Every text converts: the collection is valid.
    const auto quoted = [](const std::wstring &text) { return Quote(Utf8(text).value_or(std::string{})); };
    std::string result = "{\n  \"format\": " + Quote(CollectionFormat) + ",\n  \"version\": 1,\n  \"name\": " +
                         quoted(collection.name) + ",\n  \"charts\": [";
    bool first = true;
    for (const auto &[hash, label] : collection.charts)
    {
        result += first ? "\n" : ",\n";
        first = false;
        result += "    {\"sha256\": \"" + hash + "\"";
        for (const auto &[key, text] : {std::pair{"title", &label.title}, std::pair{"artist", &label.artist},
                                        std::pair{"pattern", &label.pattern}})
            if (!text->empty()) result += std::string(", \"") + key + "\": " + quoted(*text);
        result += "}";
    }
    return result + (first ? "]\n}\n" : "\n  ]\n}\n");
}

std::optional<std::vector<LegacyFavoriteFolder>> ReadLegacyFavoritesJson(const std::string_view source)
{
    auto in = CollectionReader(source);
    std::vector<LegacyFavoriteFolder> folders;
    unsigned members{};
    in.Object([&](const std::string &key)
    {
        if (key == "version") { members |= LegacyVersion; if (in.Unsigned() != FormatVersion) in.Fail(); }
        else if (key == "nextId") { members |= LegacyNextId; static_cast<void>(in.Unsigned()); }
        else if (key == "folders")
        {
            members |= LegacyFolders;
            in.Array([&]
            {
                LegacyFavoriteFolder folder;
                unsigned folderMembers{};
                in.Object([&](const std::string &member)
                {
                    if (member == "id") { folderMembers |= LegacyFolderId; static_cast<void>(in.Unsigned()); }
                    else if (member == "name") { folderMembers |= LegacyFolderName; folder.name = FolderName(in); }
                    else if (member == "patterns")
                    {
                        folderMembers |= LegacyFolderPatterns;
                        in.Array([&] { folder.patternPaths.push_back(in.String()); });
                    }
                    else in.Fail();
                });
                if (folderMembers != AllLegacyFolderMembers) in.Fail();
                folders.push_back(std::move(folder));
            });
        }
        else in.Fail();
    });
    in.End();
    if (in.Failed() || members != AllLegacyMembers) return std::nullopt;
    return folders;
}

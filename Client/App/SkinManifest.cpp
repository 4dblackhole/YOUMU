#include "SkinManifest.h"
#include "App/SkinTree.h"
#include "Utf8/Utf8.h"
#include <Windows.h>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>

namespace
{
    constexpr std::string_view FoldersSection = "Folders";
    // One file line: the section it is written under, whose folder the path starts from, and the path.
    struct File
    {
        std::string section;
        std::filesystem::path path;
    };
    struct Manifest
    {
        std::map<std::string, std::filesystem::path, std::less<>> folders;
        std::map<std::string, File, std::less<>> files; // By element.
    };
    std::wstring_view Trim(std::wstring_view value)
    {
        const auto first = value.find_first_not_of(L" \t\r");
        return first == value.npos ? std::wstring_view{}
                                   : value.substr(first, value.find_last_not_of(L" \t\r") - first + 1);
    }
    bool IsIdentifierCharacter(const wchar_t c)
    {
        if (c >= L'a' && c <= L'z')
            return true;
        if (c >= L'A' && c <= L'Z')
            return true;
        if (c >= L'0' && c <= L'9')
            return true;
        return c == L'.' || c == L'_' || c == L'-';
    }
    bool IsSceneSection(const std::string_view section)
    {
        return section == FoldersSection || skin_tree::IsSection(section);
    }
    std::string Identifier(std::wstring_view value)
    {
        if (value.empty() || !std::ranges::all_of(value, IsIdentifierCharacter))
            return {};
        std::string result;
        result.reserve(value.size());
        for (const auto c : value)
            result += static_cast<char>(c); // Identifier validation guarantees ASCII.
        return result;
    }
    bool Relative(const std::filesystem::path &path)
    {
        if (path.empty() || path.has_root_path())
            return false;
        if (path.native().find_first_of(L"\r\n\t:") != std::wstring::npos)
            return false;
        return std::ranges::none_of(path, [](const auto &part) { return part == L".."; });
    }
    void Diagnose(std::vector<std::string> &diagnostics, std::size_t line, std::string message)
    {
        diagnostics.push_back("skin.ini:" + std::to_string(line) + ": " + std::move(message));
    }
    std::optional<std::wstring> Decode(std::string bytes, std::vector<std::string> &diagnostics)
    {
        if (bytes.starts_with("\xEF\xBB\xBF"))
            bytes.erase(0, 3);
        if (bytes.empty())
            return std::wstring{};
        if (bytes.find('\0') != bytes.npos)
        {
            Diagnose(diagnostics, 0, "Expected UTF-8 without NUL.");
            return {};
        }
        auto decoded = utf8::ToWide(bytes);
        if (!decoded)
            Diagnose(diagnostics, 0, "Expected valid UTF-8.");
        return decoded;
    }
    Manifest Parse(std::wstring_view source, std::vector<std::string> &diagnostics)
    {
        Manifest manifest;
        std::string section;
        std::size_t lineNumber{};
        while (!source.empty())
        {
            const auto end = source.find(L'\n');
            const auto line = Trim(source.substr(0, end));
            source = end == source.npos ? std::wstring_view{} : source.substr(end + 1);
            ++lineNumber;
            if (line.empty() || line.starts_with(L';') || line.starts_with(L'#'))
                continue;
            if (line.starts_with(L'['))
            {
                section = line.ends_with(L']') ? Identifier(Trim(line.substr(1, line.size() - 2))) : "";
                if (!IsSceneSection(section))
                {
                    Diagnose(diagnostics, lineNumber, "Unknown scene section.");
                    section.clear();
                }
                continue;
            }
            const auto equals = line.find(L'=');
            const auto key = Identifier(Trim(line.substr(0, equals)));
            if (section.empty() || equals == line.npos || key.empty())
            {
                Diagnose(diagnostics, lineNumber, "Expected a scene section and key=relative/path.");
                continue;
            }
            auto value = Trim(line.substr(equals + 1));
            // Quoting preserves spaces in filenames. Backslashes are literal
            // path separators, not language-file escape sequences.
            if (value.starts_with(L'"') && value.size() >= 2 && value.ends_with(L'"'))
                value = value.substr(1, value.size() - 2);
            const std::filesystem::path relative{value};
            if (!value.empty() && (!Relative(relative) || value.find(L'"') != value.npos))
            {
                Diagnose(diagnostics, lineNumber, "Paths must stay relative without parent traversal.");
                continue;
            }
            const bool folder = section == FoldersSection;
            const auto identity = folder ? key : skin_tree::ElementOf(section, key);
            const bool added = folder ? manifest.folders.emplace(identity, relative).second
                                      : manifest.files.emplace(identity, File{section, relative}).second;
            if (!added)
                Diagnose(diagnostics, lineNumber, "Duplicate key: " + identity);
        }
        return manifest;
    }
    Manifest Read(const std::filesystem::path &root, std::vector<std::string> &diagnostics)
    {
        const auto path = root / L"skin.ini";
        std::error_code error;
        if (!std::filesystem::exists(path, error) && !error)
            return {};
        std::ifstream input(path, std::ios::binary);
        std::string bytes{std::istreambuf_iterator<char>{input}, {}};
        if (!input || input.bad())
        {
            Diagnose(diagnostics, 0, "Could not read the skin manifest.");
            return {};
        }
        const auto decoded = Decode(std::move(bytes), diagnostics);
        return decoded ? Parse(*decoded, diagnostics) : Manifest{};
    }
    // The folder of a section: the skin's own, the one of the section its files were under before, or the default.
    std::filesystem::path FolderOf(const Manifest &skin, const Manifest &defaults, const std::string_view section)
    {
        for (auto name = section; !name.empty(); name = skin_tree::FormerSection(name))
            if (const auto found = skin.folders.find(name); found != skin.folders.end() && !found->second.empty())
                return found->second;
        const auto base = defaults.folders.find(section);
        return base == defaults.folders.end() ? std::filesystem::path{} : base->second;
    }
    // The file line of an element that names a file, or nothing.
    const File *FileOf(const Manifest &skin, const std::string_view element)
    {
        const auto found = skin.files.find(element);
        return found == skin.files.end() || found->second.path.empty() ? nullptr : &found->second;
    }
    bool FileExists(const std::filesystem::path &path)
    {
        std::error_code error;
        return std::filesystem::is_regular_file(path, error) && !error;
    }
} // namespace
SkinImages LoadSkinImages(const std::filesystem::path &skinRoot, const std::filesystem::path &defaultSkinRoot)
{
    SkinImages images;
    const auto defaults = Read(defaultSkinRoot, images.diagnostics);
    const auto selected = Read(skinRoot, images.diagnostics);
    // The file of an element's line in a skin, or an empty path. A line names a file under its own section's folder.
    const auto find = [&defaults](const std::filesystem::path &root, const Manifest &skin, const File *const line)
    {
        if (line == nullptr)
            return std::filesystem::path{};
        const auto folder = FolderOf(skin, defaults, line->section);
        const auto candidate = folder.empty() ? std::filesystem::path{} : root / folder / line->path;
        return FileExists(candidate) ? candidate.lexically_normal() : std::filesystem::path{};
    };
    std::set<std::string_view> elements;
    for (const auto *const manifest : {&defaults, &selected})
        for (const auto &[element, file] : manifest->files)
            elements.insert(element);
    for (const auto element : elements)
    {
        const File *const own = FileOf(selected, element);
        const File *const base = FileOf(defaults, element);
        auto resolved = find(skinRoot, selected, own != nullptr ? own : base);
        if (!resolved.empty())
            images.ownPlaces.insert(skin_tree::PlaceOf(element));
        else
        {
            if (own != nullptr)
                images.diagnostics.push_back(std::string(element) + ": The file is unavailable; using its default.");
            resolved = find(defaultSkinRoot, defaults, base);
        }
        images.paths.emplace(element, std::move(resolved));
    }
    return images;
}

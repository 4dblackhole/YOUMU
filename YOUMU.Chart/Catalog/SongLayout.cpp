#include "Catalog/SongLayout.h"
#include "Utf8/Utf8.h"

#include <algorithm>
#include <array>
#include <cwctype>
#include <string>
#include <system_error>
#include <utility>

namespace
{
    [[nodiscard]] bool SameName(const std::filesystem::path &name, const std::wstring_view expected)
    {
        const auto &text = name.native();
        return std::ranges::equal(text, expected, [](const auto left, const auto right) {
            return std::towlower(static_cast<wint_t>(left)) == std::towlower(static_cast<wint_t>(right));
        });
    }

    // How many characters at the start of a filename name a Windows device, which opens in place of a file: the whole
    // name or what stands before its first dot, in any case ("NUL", "Con. Brio"); 0 when none does.
    [[nodiscard]] std::size_t DeviceNameLength(const std::string_view name)
    {
        constexpr std::array<std::string_view, 4> Devices{"CON", "PRN", "AUX", "NUL"};
        constexpr std::array<std::string_view, 2> Ports{"COM", "LPT"}; // With a digit 1..9.
        std::string start(name.substr(0, name.find('.')));
        start.erase(start.find_last_not_of(' ') + 1);
        std::ranges::transform(start, start.begin(), [](const char character) {
            return character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character;
        });
        if (std::ranges::find(Devices, start) != Devices.end())
            return start.size();
        const bool numbered = start.size() == 4 && start.back() >= '1' && start.back() <= '9';
        const bool port = numbered && std::ranges::find(Ports, std::string_view(start).substr(0, 3)) != Ports.end();
        return port ? start.size() : 0;
    }
    [[nodiscard]] std::string WithoutDeviceName(std::string name)
    {
        if (const auto device = DeviceNameLength(name); device != 0)
            name.insert(device, 1, '_');
        return name;
    }
} // namespace

std::string SongLayout::FileNamePart(const std::string_view text)
{
    return WithoutDeviceName(NamePart(text));
}

std::string SongLayout::NamePart(const std::string_view text)
{
    std::string part(text);
    for (auto &character : part)
    {
        const bool control = static_cast<unsigned char>(character) < 32;
        if (control || std::string_view{"<>:\"/\\|?*"}.find(character) != std::string_view::npos)
            character = '_';
    }
    const auto first = part.find_first_not_of(' ');
    if (first == std::string::npos)
        return "Unknown";
    return part.substr(first, part.find_last_not_of(' ') - first + 1);
}

std::optional<std::filesystem::path> SongLayout::SongFolderOfPattern(const std::filesystem::path &patternPath)
{
    const auto chartFolder = patternPath.parent_path().parent_path();
    if (!chartFolder.has_parent_path() || !SameName(chartFolder.filename(), ChartFolder))
        return std::nullopt;
    return chartFolder.parent_path();
}

std::optional<std::filesystem::path> SongLayout::SongFolderOfMusic(const std::filesystem::path &metadataPath)
{
    const auto musicFolder = metadataPath.parent_path();
    if (!musicFolder.has_parent_path() || !SameName(musicFolder.filename(), MusicFolder))
        return std::nullopt;
    return musicFolder.parent_path();
}

SongLayout::Metadata SongLayout::FindMusicMetadata(const std::filesystem::path &songFolder)
{
    if (songFolder.empty())
        return MetadataProblem::Missing;
    std::optional<std::filesystem::path> found;
    std::error_code error;
    std::filesystem::directory_iterator iterator(songFolder / MusicFolder, error);
    for (const std::filesystem::directory_iterator end; !error && iterator != end; iterator.increment(error))
    {
        std::error_code typeError;
        if (!iterator->is_regular_file(typeError) || !SameName(iterator->path().extension(), L".ymm"))
            continue;
        if (found)
            return MetadataProblem::Multiple;
        found = iterator->path();
    }
    if (error || !found)
        return MetadataProblem::Missing;
    return std::move(*found);
}

SongLayout::Metadata SongLayout::FindMusicMetadataOfPattern(const std::filesystem::path &patternPath)
{
    const auto folder = SongFolderOfPattern(patternPath);
    return folder ? FindMusicMetadata(*folder) : Metadata{MetadataProblem::Missing};
}

std::optional<std::filesystem::path> SongLayout::BackgroundPath(
    const std::optional<std::filesystem::path> &songFolder, const std::filesystem::path &backgroundFile)
{
    if (!songFolder || backgroundFile.empty())
        return std::nullopt;
    return *songFolder / BackgroundFolder / backgroundFile;
}

std::optional<std::filesystem::path> SongLayout::BackgroundPathOfPattern(const std::filesystem::path &patternPath,
                                                                         const std::filesystem::path &backgroundFile)
{
    return BackgroundPath(SongFolderOfPattern(patternPath), backgroundFile);
}

std::filesystem::path SongLayout::FolderName(const std::string_view first, const std::string_view second)
{
    std::string name = WithoutDeviceName(NamePart(first) + " - " + NamePart(second));
    // Windows drops trailing dots, which would make the created folder differ from this name.
    // The first part never ends in a dot or space after " - ", so the name stays non-empty.
    while (name.back() == '.' || name.back() == ' ')
        name.pop_back();
    return utf8::PathFromUtf8Lossy(name);
}

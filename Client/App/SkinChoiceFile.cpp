#include "App/SkinChoiceFile.h"

#include "App/FileAccess.h"
#include "Utf8/Utf8.h"
#include "Utility/SharedFile.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <system_error>
#include <utility>
#include <variant>

namespace
{
    constexpr std::string_view Section = "Skin", Bom = "\xEF\xBB\xBF", NewLine = "\r\n";
    // Far above any set of choices; a larger file is not one of them.
    constexpr std::uint64_t MaximumBytes = 1024 * 1024;

    [[nodiscard]] std::string_view Trim(const std::string_view value)
    {
        const auto first = value.find_first_not_of(" \t\r\n");
        return first == value.npos ? std::string_view{}
                                   : value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
    }

    // One line of the file with its line end.
    struct Line
    {
        std::string text;
        bool inSection{};  // Below [Skin].
        bool isHeader{};   // [Skin] itself.
        std::string place; // The name before '=' of a line below [Skin]; empty for any other line.
        std::string_view Value() const { return Trim(std::string_view(text).substr(text.find('=') + 1)); }
    };

    [[nodiscard]] std::vector<Line> Lines(std::string_view text)
    {
        std::vector<Line> lines;
        bool inSection = false;
        while (!text.empty())
        {
            const auto end = text.find('\n');
            Line line{std::string(text.substr(0, end == text.npos ? end : end + 1)), {}, {}, {}};
            text.remove_prefix(line.text.size());
            auto content = std::string_view(line.text);
            if (lines.empty() && content.starts_with(Bom))
                content.remove_prefix(Bom.size());
            content = Trim(content);
            if (content.starts_with('['))
            {
                inSection = content.ends_with(']') && Trim(content.substr(1, content.size() - 2)) == Section;
                line.isHeader = inSection;
            }
            line.inSection = inSection;
            const bool comment = content.starts_with(';') || content.starts_with('#');
            const bool choice = inSection && !line.isHeader && !comment;
            const auto equals = content.find('=');
            if (choice && equals != content.npos)
                line.place = Trim(content.substr(0, equals));
            lines.push_back(std::move(line));
        }
        return lines;
    }

    // The name of one folder in Skins, or nothing.
    [[nodiscard]] std::optional<std::wstring> FolderName(const std::string_view value)
    {
        auto name = utf8::ToWide(value);
        if (!name || name->empty())
            return std::nullopt;
        if (*name == L"." || *name == L".." || name->find_first_of(L"/\\:\r\n") != std::wstring::npos)
            return std::nullopt;
        return name;
    }

    // Puts the choice on the place's first line; the place's other lines go, so none of them counts later.
    void Apply(std::vector<Line> &lines, const std::string &place, const std::optional<std::string> &skin,
               const std::string_view newLine)
    {
        const auto isPlace = [&place](const Line &line) { return line.place == place; };
        const auto first = std::ranges::find_if(lines, isPlace);
        if (first != lines.end())
        {
            const auto keep = skin ? std::next(first) : first;
            lines.erase(std::remove_if(keep, lines.end(), isPlace), lines.end());
            if (skin)
            {
                const auto value = first->text.find_first_not_of(" \t", first->text.find('=') + 1);
                const auto end = std::min(first->text.find_first_of("\r\n"), first->text.size());
                const auto from = std::min(value, end);
                first->text.replace(from, end - from, *skin);
            }
            return;
        }
        if (!skin)
            return;
        // After the last choice of the section, so a comment that closes the file stays last.
        const auto isSection = [](const Line &line) { return line.isHeader || !line.place.empty(); };
        auto last = std::find_if(lines.rbegin(), lines.rend(), isSection);
        const auto endLine = [newLine](std::string &text) {
            if (!text.empty() && !text.ends_with('\n'))
                text += newLine;
        };
        if (last == lines.rend())
        {
            if (!lines.empty())
            {
                endLine(lines.back().text);
                lines.push_back({std::string(newLine), {}, {}, {}});
            }
            lines.push_back({"[" + std::string(Section) + "]" + std::string(newLine), true, true, {}});
            last = lines.rbegin();
        }
        endLine(last->text);
        lines.insert(last.base(), {place + "=" + *skin + std::string(newLine), true, false, place});
    }

    // The file's text, empty without a file.
    struct Unusable
    {
        std::string reason;
    };
    [[nodiscard]] std::variant<std::string, Unusable> Read(const std::filesystem::path &path)
    {
        std::error_code error;
        const bool exists = std::filesystem::exists(path, error);
        if (error)
            return Unusable{FileSystemProblem(error, path)};
        if (!exists)
            return std::string{};
        auto text = ReadWholeFile(path, MaximumBytes);
        if (!text)
            return Unusable{"Unable to read " + utf8::PathToUtf8Lossy(path)};
        // Text in another encoding would be cut into wrong lines.
        const bool readable = text->find('\0') == text->npos && utf8::IsValid(*text);
        if (!readable)
            return Unusable{"Not UTF-8: " + utf8::PathToUtf8Lossy(path)};
        return std::move(*text);
    }
} // namespace

void SkinChoiceFile::Use(const std::string_view text)
{
    choices_.clear();
    diagnostics_.clear();
    std::size_t number = 0;
    for (const Line &line : Lines(text))
    {
        ++number;
        // A place without a skin follows the one above, as one without a line.
        if (line.place.empty() || line.Value().empty())
            continue;
        const auto told = [&](const std::string_view what) {
            diagnostics_.push_back("Skins/skin.ini:" + std::to_string(number) + ": " + std::string(what));
        };
        auto name = FolderName(line.Value());
        if (!name)
            told("not the name of a skin folder");
        else if (!choices_.emplace(line.place, std::move(*name)).second)
            told("the place has a line already");
    }
}

std::optional<std::string> SkinChoiceFile::Load()
{
    auto read = Read(path_);
    if (auto *const unusable = std::get_if<Unusable>(&read))
    {
        choices_.clear();
        diagnostics_.clear();
        return std::move(unusable->reason);
    }
    Use(std::get<std::string>(read));
    return std::nullopt;
}

std::optional<std::string> SkinChoiceFile::Change(const std::span<const SkinChoiceChange> changes)
{
    auto read = Read(path_);
    if (auto *const unusable = std::get_if<Unusable>(&read))
        return std::move(unusable->reason);
    const auto &before = std::get<std::string>(read);
    auto lines = Lines(before);
    const bool plainLines = before.find('\n') != before.npos && before.find(NewLine) == before.npos;
    for (const auto &[place, skin] : changes)
    {
        std::optional<std::string> name;
        if (skin)
        {
            name = utf8::ToUtf8(*skin);
            if (!name || !FolderName(*name))
                return "Not the name of a skin folder.";
        }
        Apply(lines, place, name, plainLines ? NewLine.substr(1) : NewLine);
    }
    std::string after;
    for (const Line &line : lines)
        after += line.text;
    if (after != before)
    {
        std::error_code error;
        std::filesystem::create_directories(path_.parent_path(), error);
        if (error)
            return FileSystemProblem(error, path_.parent_path());
        if (const auto failure = ReplaceWholeFile(path_, {after}))
            return FileSystemProblem(failure->error, path_);
    }
    Use(after);
    return std::nullopt;
}

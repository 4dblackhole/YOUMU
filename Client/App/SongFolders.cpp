#include "SongFolders.h"
#include "Utf8/Utf8.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cwctype>
#include <utility>

namespace
{
    constexpr std::wstring_view OwnSongsName = L"Songs";
    constexpr std::wstring_view Blanks = L" \t\u3000";

    [[nodiscard]] std::wstring Lowercase(std::wstring text)
    {
        std::ranges::transform(text, text.begin(), [](const wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        return text;
    }

    [[nodiscard]] std::wstring Trimmed(const std::wstring &text)
    {
        const auto first = text.find_first_not_of(Blanks);
        if (first == std::wstring::npos)
            return {};
        return text.substr(first, text.find_last_not_of(Blanks) - first + 1);
    }

    // Written on one line of Option.ini.
    [[nodiscard]] bool IsOneLine(const std::wstring &text)
    {
        const bool plain = std::ranges::none_of(text, [](const wchar_t ch) { return ch < L' ' || ch == L'\x7F'; });
        return plain && utf8::ToUtf8(text).has_value();
    }

    // The folder as text that ends with a separator, so that one folder's text starts another's inside it.
    [[nodiscard]] std::wstring PlaceKey(const std::filesystem::path &folder)
    {
        auto key = Lowercase(folder.lexically_normal().generic_wstring());
        if (!key.ends_with(L'/'))
            key += L'/';
        return key;
    }

    // Where the folder at `place` is once the one at `removed` is gone.
    [[nodiscard]] std::optional<std::size_t> After(const std::optional<std::size_t> place, const std::size_t removed)
    {
        if (!place || *place == removed)
            return std::nullopt;
        return *place > removed ? *place - 1 : *place;
    }
} // namespace

std::filesystem::path SongFolderPlaces::Resolve(const std::filesystem::path &path) const
{
    if (path.empty())
        return ownSongs;
    return (path.is_absolute() ? path : executable / path).lexically_normal();
}

std::string_view SongFolderProblemText(const SongFolderProblem problem) noexcept
{
    // In SongFolderProblem's order.
    static constexpr std::array<std::string_view, 6> Texts{
        "A Songs folder needs a name.",
        "A Songs folder's name must be one line of at most 64 characters.",
        "Two Songs folders have the same name.",
        "A Songs folder's path must be fully absolute or relative to the executable directory, on one line.",
        "Two Songs folders are the same or one is inside the other.",
        "There are too many Songs folders.",
    };
    static_assert(Texts.size() == static_cast<std::size_t>(SongFolderProblem::TooMany) + 1);
    return Texts[static_cast<std::size_t>(problem)];
}

SongFolders::SongFolders() : folders_{{std::wstring(OwnSongsName), {}}}
{
}

SongFolders SongFolders::Of(std::filesystem::path path)
{
    SongFolders folders;
    auto name = NameFor(path);
    folders.folders_.front() = {std::move(name), std::move(path)};
    return folders;
}

std::wstring SongFolders::NameFor(const std::filesystem::path &path)
{
    const auto folder = path.has_filename() ? path : path.parent_path();
    auto name = Trimmed(folder.has_filename() ? folder.filename().wstring() : folder.root_name().wstring());
    if (name.empty() || name == L"." || name == L"..")
        name = OwnSongsName;
    if (name.size() > MaximumNameLength)
    {
        name.resize(MaximumNameLength);
        // The cut may leave the first half of a character of two units, which no file can hold.
        if (IS_HIGH_SURROGATE(name.back()))
            name.pop_back();
    }
    return name;
}

std::optional<std::size_t> SongFolders::Shown(const Screen screen) const noexcept
{
    return screen == Screen::Editor ? editor_ : gameplay_;
}

std::optional<SongFolderProblem> SongFolders::Check(const SongFolder &folder, const std::optional<std::size_t> replaced,
                                                    const SongFolderPlaces &places) const
{
    if (folder.name.empty())
        return SongFolderProblem::NameEmpty;
    if (folder.name.size() > MaximumNameLength || !IsOneLine(folder.name))
        return SongFolderProblem::NameInvalid;
    if (const auto same = Find(folder.name); same && same != replaced)
        return SongFolderProblem::NameTaken;
    const bool rooted = folder.path.has_root_path() && !folder.path.is_absolute();
    if (rooted || !IsOneLine(folder.path.native()))
        return SongFolderProblem::PathInvalid;
    const auto place = PlaceKey(places.Resolve(folder.path));
    for (std::size_t index = 0; index < folders_.size(); ++index)
    {
        const auto other = PlaceKey(places.Resolve(folders_[index].path));
        if (index != replaced && (place.starts_with(other) || other.starts_with(place)))
            return SongFolderProblem::PathTaken;
    }
    return std::nullopt;
}

std::optional<SongFolderProblem> SongFolders::Add(SongFolder folder, const SongFolderPlaces &places)
{
    folder.name = Trimmed(folder.name);
    if (folders_.size() >= MaximumFolders)
        return SongFolderProblem::TooMany;
    if (const auto problem = Check(folder, std::nullopt, places))
        return problem;
    folders_.push_back(std::move(folder));
    return std::nullopt;
}

std::optional<SongFolderProblem> SongFolders::Replace(const std::size_t index, SongFolder folder,
                                                      const SongFolderPlaces &places)
{
    folder.name = Trimmed(folder.name);
    if (const auto problem = Check(folder, index, places))
        return problem;
    folders_[index] = std::move(folder);
    return std::nullopt;
}

std::optional<SongFolderProblem> SongFolders::PlaceImport(std::filesystem::path path, const SongFolderPlaces &places)
{
    const auto place = PlaceKey(places.Resolve(path));
    for (std::size_t index = 0; index < folders_.size(); ++index)
    {
        if (index == import_ || PlaceKey(places.Resolve(folders_[index].path)) != place)
            continue;
        import_ = index;
        return std::nullopt;
    }
    // A name the folder only had from its place follows the new place, unless another folder has that one.
    const auto &old = folders_[import_];
    auto name = NameFor(path);
    const auto taken = Find(name);
    const bool free = !taken || taken == import_;
    if (old.name != NameFor(old.path) || !free)
        name = old.name;
    return Replace(import_, {std::move(name), std::move(path)}, places);
}

void SongFolders::Remove(const std::size_t index)
{
    folders_.erase(folders_.begin() + static_cast<std::ptrdiff_t>(index));
    // New songs go to the first folder when theirs is gone, and a song select that showed it shows every folder.
    import_ = After(import_, index).value_or(0);
    gameplay_ = After(gameplay_, index);
    editor_ = After(editor_, index);
    if (folders_.empty())
        folders_.push_back({std::wstring(OwnSongsName), {}});
}

void SongFolders::Move(const std::size_t index, const int step)
{
    const auto target = static_cast<std::ptrdiff_t>(index) + step;
    if (target < 0 || target >= static_cast<std::ptrdiff_t>(folders_.size()))
        return;
    const auto other = static_cast<std::size_t>(target);
    std::swap(folders_[index], folders_[other]);
    const auto follow = [&](std::size_t &place) {
        if (place == index)
            place = other;
        else if (place == other)
            place = index;
    };
    follow(import_);
    for (auto *shown : {&gameplay_, &editor_})
        if (*shown)
            follow(**shown);
}

void SongFolders::SetImport(const std::size_t index)
{
    import_ = std::min(index, folders_.size() - 1);
}

void SongFolders::Show(const Screen screen, const std::optional<std::size_t> index)
{
    auto &shown = screen == Screen::Editor ? editor_ : gameplay_;
    shown = index && *index < folders_.size() ? index : std::nullopt;
}

std::optional<std::size_t> SongFolders::Find(const std::wstring_view name) const
{
    const auto wanted = Lowercase(std::wstring(name));
    const auto found = std::ranges::find(folders_, wanted, [](const SongFolder &folder) { return Lowercase(folder.name); });
    if (found == folders_.end())
        return std::nullopt;
    return static_cast<std::size_t>(found - folders_.begin());
}

#include "App/SkinPlaces.h"
#include "App/SkinTree.h"
#include "Contract/ContractFailure.h"

#include <algorithm>
#include <array>
#include <cwctype>
#include <utility>

namespace
{
    // What skin.ini may name as a sound (Assets.md); every other file is a picture.
    constexpr std::array<std::wstring_view, 3> SoundExtensions{L".wav", L".mp3", L".ogg"};

    [[nodiscard]] bool IsSound(const std::filesystem::path &file)
    {
        auto extension = file.extension().wstring();
        std::ranges::transform(extension, extension.begin(),
                               [](const wchar_t letter) { return static_cast<wchar_t>(std::towlower(letter)); });
        return std::ranges::find(SoundExtensions, extension) != SoundExtensions.end();
    }
} // namespace

SkinPlaces::SkinPlaces(const std::map<std::string, std::filesystem::path, std::less<>> &files)
{
    for (const auto &group : skin_tree::Groups())
    {
        SkinPlace place{.name = std::string(group.name)};
        place.above = Find(skin_tree::Above(group.name));
        if (place.above)
        {
            place.depth = all_[*place.above].depth + 1;
            all_[*place.above].below.push_back(all_.size());
        }
        all_.push_back(std::move(place));
    }
    std::vector<std::pair<std::size_t, const std::string *>> elements;
    for (const auto &[element, file] : files)
        elements.emplace_back(skin_tree::OrderOf(element), &element);
    std::ranges::stable_sort(elements, {}, &std::pair<std::size_t, const std::string *>::first);
    for (const auto &[order, element] : elements)
        Add(*element, IsSound(files.at(*element)));
}

std::optional<std::size_t> SkinPlaces::Find(const std::string_view name) const noexcept
{
    const auto found = std::ranges::find(all_, name, &SkinPlace::name);
    return found == all_.end() ? std::nullopt : std::optional{static_cast<std::size_t>(found - all_.begin())};
}

std::size_t SkinPlaces::LeafOf(const std::string_view element)
{
    const auto name = skin_tree::PlaceOf(element);
    if (const auto known = Find(name))
        return *known;
    std::string_view above = skin_tree::Above(name);
    std::optional<std::size_t> group = Find(above);
    while (!group && !above.empty())
    {
        above = skin_tree::Above(above);
        group = Find(above);
    }
    if (!group)
        FailContract("Every place of the skin tree is below the whole.");
    // A leaf right below the whole keeps its name; the others leave their group's away.
    const bool inName = name.starts_with(std::string(above) + ".");
    SkinPlace leaf{.name = name, .label = inName ? name.substr(above.size() + 1) : name, .above = group};
    leaf.depth = all_[*group].depth + 1;
    all_[*group].below.push_back(all_.size());
    all_.push_back(std::move(leaf));
    return all_.size() - 1;
}

void SkinPlaces::Add(const std::string &element, const bool sound)
{
    for (std::optional<std::size_t> at = LeafOf(element); at; at = all_[*at].above)
        (sound ? all_[*at].sounds : all_[*at].pictures).push_back(element);
}

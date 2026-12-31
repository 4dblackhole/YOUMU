#include "App/SkinSetSelection.h"
#include "App/SkinTree.h"
#include "GameLog/GameLog.h"
#include "Utf8/Utf8.h"

#include <Windows.h>
#include <algorithm>
#include <array>
#include <utility>

namespace
{
    constexpr std::wstring_view DefaultSkin = L"Default Skin";
    // Whether the engine reads the file as sound: the decoder that loads it for playing, run to the end.
    [[nodiscard]] bool Decodes(const std::filesystem::path &file)
    {
        bool heard = false;
        const auto failed = PhantomCore::TryDecodeAudioPcm(
            file, {}, [&heard](std::uint32_t, std::uint32_t, const std::span<const float> samples)
            { heard = heard || !samples.empty(); });
        return !failed && heard;
    }
} // namespace

std::filesystem::path SkinSetSelection::SkinsRoot() const
{
    return assets_.UserAssetRoot() / L"Skins";
}

std::filesystem::path SkinSetSelection::DefaultsRoot() const
{
    return assets_.Root() / L"assets/skins/Default Skin";
}

const SkinImages &SkinSetSelection::Table(const std::wstring_view name) const
{
    if (const auto found = tables_.find(name); found != tables_.end())
        return found->second;
    ++tableReads_;
    auto images = LoadSkinImages(SkinsRoot() / name, DefaultsRoot());
    for (const auto &diagnostic : images.diagnostics)
        OutputDebugStringA((diagnostic + "\n").c_str());
    return tables_.emplace(name, std::move(images)).first->second;
}

const SkinImages &SkinSetSelection::Defaults() const
{
    if (!defaultImages_)
    {
        ++tableReads_;
        defaultImages_ = LoadSkinImages(DefaultsRoot(), DefaultsRoot());
    }
    return *defaultImages_;
}

std::vector<std::wstring> SkinSetSelection::AvailableNames() const
{
    std::vector<std::wstring> names{std::wstring(DefaultSkin)};
    std::error_code error;
    const std::filesystem::path root = SkinsRoot();
    for (std::filesystem::directory_iterator entry(root, error), end;
         !error && entry != end; entry.increment(error))
    {
        if (!entry->is_directory(error) || entry->is_symlink(error))
        {
            error.clear();
            continue;
        }
        std::wstring name = entry->path().filename().wstring();
        if (name != DefaultSkin && name.find_first_of(L"\r\n") == std::wstring::npos)
            names.push_back(std::move(name));
    }
    std::ranges::sort(names.begin() + 1, names.end());
    return names;
}

void SkinSetSelection::Initialize(const std::wstring &savedName)
{
    savedName_ = savedName;
    fileProblem_ = file_.Load();
    if (fileProblem_)
        game_log::Write("skin choices not read: " + *fileProblem_);
    UseChoices();
}

void SkinSetSelection::UseChoices()
{
    for (const auto &diagnostic : file_.Diagnostics())
        game_log::Write("skin choices: " + diagnostic);
    const auto names = AvailableNames();
    const auto &choices = file_.Choices();
    chosen_.clear();
    for (const auto &[place, skin] : choices)
        if (std::ranges::find(names, skin) != names.end())
            chosen_.emplace(place, skin);
        else
            game_log::Write("skin choices: no skin folder for " + place + ": " + utf8::ToUtf8Lossy(skin));
    TellUnknownPlaces();
    if (!choices.contains(skin_tree::Whole) && std::ranges::find(names, savedName_) != names.end())
        chosen_.emplace(skin_tree::Whole, savedName_);
    currentName_ = chosen_.try_emplace(std::string(skin_tree::Whole), DefaultSkin).first->second;
    ++revision_;
    tables_.clear();
    images_.clear();
    sounds_.clear();
}

// A name typed by hand that is no place of the tree changes nothing; the log says so.
void SkinSetSelection::TellUnknownPlaces() const
{
    for (const auto &[place, skin] : chosen_)
    {
        if (place == skin_tree::Whole)
            continue;
        const auto isBelow = [&place](const auto &entry)
        { return skin_tree::IsWithin(skin_tree::PlaceOf(entry.first), place); };
        if (std::ranges::none_of(Defaults().paths, isBelow))
            game_log::Write("skin choices: no place is named " + place);
    }
}

std::optional<std::string> SkinSetSelection::KeepSavedName()
{
    if (fileProblem_)
        return fileProblem_;
    // No line already means the Default Skin.
    if (file_.Choices().contains(skin_tree::Whole) || savedName_ == DefaultSkin)
        return std::nullopt;
    const std::array changes{SkinChoiceChange{std::string(skin_tree::Whole), savedName_}};
    return file_.Change(changes);
}

const std::wstring &SkinSetSelection::CurrentName() const noexcept { return currentName_; }
std::uint64_t SkinSetSelection::Revision() const noexcept { return revision_; }

std::optional<std::string> SkinSetSelection::Select(const std::wstring &name)
{
    if (name == currentName_)
        return std::nullopt;
    const std::array changes{SkinChoiceChange{std::string(skin_tree::Whole), name}};
    return Choose(changes);
}

std::optional<std::string> SkinSetSelection::Choose(const std::span<const SkinChoiceChange> changes)
{
    const auto names = AvailableNames();
    for (const auto &change : changes)
        if (change.skin && std::ranges::find(names, *change.skin) == names.end())
            return "The selected skin set folder is unavailable.";
    if (auto problem = file_.Change(changes))
        return problem;
    fileProblem_.reset();
    UseChoices();
    return std::nullopt;
}

std::filesystem::path SkinSetSelection::Sound(const std::string_view section, const std::string_view key) const
{
    auto element = skin_tree::ElementOf(section, key);
    if (const auto found = sounds_.find(element); found != sounds_.end())
        return found->second;
    auto path = Playable(element, Image(section, key));
    return sounds_.emplace(std::move(element), std::move(path)).first->second;
}

std::filesystem::path SkinSetSelection::CandidateSound(const std::string_view place,
                                                       const std::optional<std::wstring> &skin,
                                                       const std::string_view element) const
{
    return Playable(element, CandidateImage(place, skin, element));
}

std::filesystem::path SkinSetSelection::Playable(const std::string_view element, std::filesystem::path path) const
{
    const auto &defaults = Defaults().paths;
    const auto fallback = defaults.find(element);
    if (fallback == defaults.end() || path == fallback->second || Decodes(path))
        return path;
    game_log::Write("skin sound does not decode, using the default: " + utf8::PathToUtf8Lossy(path));
    return fallback->second;
}

std::filesystem::path SkinSetSelection::DefaultImageFor(const std::filesystem::path &image) const
{
    for (const auto &[name, images] : tables_)
    {
        const auto key =
            std::ranges::find_if(images.paths, [&image](const auto &entry) { return entry.second == image; });
        if (key == images.paths.end())
            continue;
        const SkinImages &defaults = Defaults();
        const auto fallback = defaults.paths.find(key->first);
        const bool other = fallback != defaults.paths.end() && fallback->second != image;
        return other ? fallback->second : std::filesystem::path{};
    }
    return {};
}

std::filesystem::path SkinSetSelection::StateImage(const std::string_view scene, const std::string_view key,
                                                  const std::string_view state) const
{
    auto stateImage = Image(scene, std::string(key) + "." + std::string(state));
    if (stateImage.empty())
        return {};
    const auto defaults = DefaultsRoot().lexically_normal();
    const auto fromDefaults = [&defaults](const std::filesystem::path &image)
    {
        const auto relative = image.lexically_normal().lexically_relative(defaults);
        return !relative.empty() && *relative.begin() != "..";
    };
    if (fromDefaults(Image(scene, key)) != fromDefaults(stateImage))
        return {};
    return stateImage;
}

std::filesystem::path SkinSetSelection::Image(std::string_view scene, std::string_view key) const
{
    auto element = skin_tree::ElementOf(scene, key);
    if (const auto found = images_.find(element); found != images_.end())
        return found->second;
    auto image = Find(element, OrderFrom(skin_tree::PlaceOf(element)));
    return images_.emplace(std::move(element), std::move(image)).first->second;
}

std::filesystem::path SkinSetSelection::CandidateImage(const std::string_view place,
                                                       const std::optional<std::wstring> &skin,
                                                       const std::string_view element) const
{
    auto order = OrderFrom(skin_tree::Above(place));
    if (skin)
        order.insert(order.begin(), *skin);
    return Find(element, order);
}

std::optional<std::wstring> SkinSetSelection::ChosenFor(const std::string_view place) const
{
    const auto found = chosen_.find(place);
    return found == chosen_.end() ? std::nullopt : std::optional{found->second};
}

std::wstring SkinSetSelection::InUseFor(const std::string_view place) const
{
    return std::wstring(OrderFrom(place).front());
}

std::vector<std::wstring_view> SkinSetSelection::OrderFrom(std::string_view place) const
{
    std::vector<std::wstring_view> order;
    for (; !place.empty(); place = skin_tree::Above(place))
        if (const auto found = chosen_.find(place); found != chosen_.end())
            order.push_back(found->second);
    // Without Initialize nothing is chosen.
    if (order.empty())
        order.push_back(currentName_);
    return order;
}

std::filesystem::path SkinSetSelection::Find(const std::string_view element,
                                             const std::span<const std::wstring_view> order) const
{
    const auto place = skin_tree::PlaceOf(element);
    // The Default Skin answers for every element: chosen for a place, it ends the search there.
    const auto answers = [&](const std::wstring_view skin)
    { return skin == DefaultSkin || Table(skin).ownPlaces.contains(place); };
    const auto first = std::ranges::find_if(order, answers);
    const SkinImages &images = first == order.end() ? Defaults() : Table(*first);
    const auto found = images.paths.find(element);
    return found == images.paths.end() ? std::filesystem::path{} : found->second;
}

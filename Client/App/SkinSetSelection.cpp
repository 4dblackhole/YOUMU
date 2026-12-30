#include "App/SkinSetSelection.h"
#include "GameLog/GameLog.h"
#include "Utf8/Utf8.h"

#include <Windows.h>
#include <algorithm>
#include <utility>

namespace
{
    constexpr std::string_view HitSoundSection = "HitSounds";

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

SkinImages SkinSetSelection::LoadImages(const std::wstring &name) const
{
    ++tableReads_;
    auto images = LoadSkinImages(SkinsRoot() / name, DefaultsRoot());
    for (const auto &diagnostic : images.diagnostics)
        OutputDebugStringA((diagnostic + "\n").c_str());
    return images;
}

const SkinImages &SkinSetSelection::Current() const
{
    if (!images_)
        images_ = LoadImages(currentName_);
    return *images_;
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
    std::vector<std::wstring> names{L"Default Skin"};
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
        if (name != L"Default Skin" && name.find_first_of(L"\r\n") == std::wstring::npos)
            names.push_back(std::move(name));
    }
    std::ranges::sort(names.begin() + 1, names.end());
    return names;
}

void SkinSetSelection::Initialize(const std::wstring &savedName)
{
    const auto names = AvailableNames();
    currentName_ = std::ranges::find(names, savedName) != names.end()
        ? savedName : L"Default Skin";
    ++revision_;
    images_.reset();
    resolved_.clear();
    sounds_.clear();
}

const std::wstring &SkinSetSelection::CurrentName() const noexcept { return currentName_; }
std::uint64_t SkinSetSelection::Revision() const noexcept { return revision_; }

std::optional<std::string> SkinSetSelection::Select(const std::wstring &name)
{
    const auto names = AvailableNames();
    if (std::ranges::find(names, name) == names.end())
        return "The selected skin set folder is unavailable.";
    if (name != currentName_)
    {
        currentName_ = name;
        ++revision_;
        images_.reset();
        resolved_.clear();
        sounds_.clear();
    }
    return std::nullopt;
}

std::filesystem::path SkinSetSelection::Resolve(const std::filesystem::path &relativePath) const
{
    // The editor asks for its tool pictures every frame; the disk is asked once per path and chosen set.
    if (const auto found = resolved_.find(relativePath); found != resolved_.end())
        return found->second;
    auto path = assets_.ResolveSkin(SkinsRoot() / currentName_, relativePath);
    resolved_.emplace(relativePath, path);
    return path;
}

std::filesystem::path SkinSetSelection::Sound(const std::string_view key) const
{
    if (const auto found = sounds_.find(key); found != sounds_.end())
        return found->second;
    auto path = Image(HitSoundSection, key);
    const auto &defaults = Defaults().paths;
    const auto fallback = defaults.find(SkinImageKey(HitSoundSection, key));
    if (fallback != defaults.end() && path != fallback->second && !Decodes(path))
    {
        game_log::Write("skin sound does not decode, using the default: " + utf8::PathToUtf8Lossy(path));
        path = fallback->second;
    }
    sounds_.emplace(std::string(key), path);
    return path;
}

std::filesystem::path SkinSetSelection::DefaultImageFor(const std::filesystem::path &image) const
{
    const SkinImages &images = Current();
    const auto key = std::ranges::find_if(images.paths, [&image](const auto &entry) { return entry.second == image; });
    if (key == images.paths.end())
        return {};
    const SkinImages &defaults = Defaults();
    const auto fallback = defaults.paths.find(key->first);
    if (fallback == defaults.paths.end() || fallback->second == image)
        return {};
    return fallback->second;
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
    const SkinImages &images = Current();
    const auto found = images.paths.find(SkinImageKey(scene, key));
    return found == images.paths.end() ? std::filesystem::path{} : found->second;
}

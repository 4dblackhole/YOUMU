#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

inline constexpr int BuiltInAssetResourceId = 101;

// The folder of the running executable, asked of Windows on every call. Nothing is kept, so this is not state:
// it is for code that runs before BuiltInAssets exists (the game log names the game folder with it, and wWinMain
// places the log). Everything later borrows BuiltInAssets::ExecutableDirectory. Empty when Windows cannot say.
[[nodiscard]] std::filesystem::path FindExecutableDirectory() noexcept;

// The folder of the user's loose assets (Songs, Skins, Languages, ...) for an executable in executableDirectory:
// ../../../Client/Assets relative to it when that directory exists (a development build), otherwise Asset beside it
// (a deployed copy). Looked up again on every call; BuiltInAssets keeps the answer it got at Install.
[[nodiscard]] std::filesystem::path FindUserAssetRoot(const std::filesystem::path &executableDirectory);

// The executable's built-in asset pack installed in a versioned per-user cache, and the folders the game reads
// loose files from. One per process: wWinMain owns it, declared before the game client, and lends it by const
// reference to everything that resolves an asset path (the game client, its skin selection and fonts, the Scenes
// and their views), all of which it outlives. Nothing in it changes after Install, so any thread may read it.
class BuiltInAssets final
{
  public:
    // Installs the RCDATA pack into the per-user cache, or reuses a complete earlier install, and finds the folders.
    // On failure returns nothing and error says why.
    [[nodiscard]] static std::optional<BuiltInAssets> Install(std::string &error) noexcept;

    BuiltInAssets(const BuiltInAssets &) = delete;
    BuiltInAssets &operator=(const BuiltInAssets &) = delete;
    // Moves only hand a new object to its owner (out of Install); nothing borrows it before that.
    BuiltInAssets(BuiltInAssets &&) noexcept = default;
    BuiltInAssets &operator=(BuiltInAssets &&) noexcept = default;
    ~BuiltInAssets() = default;

    // The installed pack: <LocalAppData>/YOUMU/BuiltInAssets/<hash>.
    [[nodiscard]] const std::filesystem::path &Root() const noexcept { return root_; }
    [[nodiscard]] const std::filesystem::path &ExecutableDirectory() const noexcept { return executableDirectory_; }
    // FindUserAssetRoot's answer at Install, kept for the whole run.
    [[nodiscard]] const std::filesystem::path &UserAssetRoot() const noexcept { return userAssetRoot_; }
    [[nodiscard]] std::filesystem::path UserSongsRoot() const;

    // A file of the pack. A path that leaves the pack is a mistake in the calling code (FailContract); a file gone
    // from the cache throws (Install checked the cache complete, so only a cache damaged during the run gets there).
    [[nodiscard]] std::filesystem::path Resolve(const std::filesystem::path &relativePath) const;
    // The bytes of a file of the pack, read in place from the executable's RCDATA resource, so nothing on disk is
    // involved. The executable's image owns them and they live until the process ends, longer than this object and
    // anything that borrows them (the fonts read from them). A name the pack lacks, or a path that leaves it, is a mistake
    // in the calling code (FailContract).
    [[nodiscard]] std::span<const std::byte> Embedded(const std::filesystem::path &relativePath) const;

    // Returns a user-provided file when it exists, otherwise the matching file from the embedded Default Skin.
    // The fallback is selected per file so partial user skins remain usable.
    [[nodiscard]] std::filesystem::path ResolveSkin(const std::filesystem::path &preferredSkinRoot,
                                                    const std::filesystem::path &relativePath) const;
    // The loose Default Skin under the user asset root first, then the embedded one, per file.
    [[nodiscard]] std::filesystem::path ResolveDefaultSkin(const std::filesystem::path &relativePath) const;

  private:
    // One file of the RCDATA pack. The bytes are borrowed from the executable's image (see Embedded).
    struct EmbeddedFile
    {
        std::filesystem::path relativePath;
        std::span<const std::byte> bytes;
    };

    BuiltInAssets(std::filesystem::path root, std::filesystem::path executableDirectory,
                  std::filesystem::path userAssetRoot, std::vector<EmbeddedFile> embedded) noexcept;

    std::filesystem::path root_;
    std::filesystem::path executableDirectory_;
    std::filesystem::path userAssetRoot_;
    std::vector<EmbeddedFile> embedded_;
};

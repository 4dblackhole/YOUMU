#pragma once

#include "PhantomCore.h"

#include "App/SkinManifest.h"
#include "YOUMUAssets.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// The selected skin set and its image table. The game client (YOUMUGame) owns one as a value member and lends it
// to the Scenes and views it creates, which never outlive it; Options changes it through Select.
// The tables are read from disk when the set is made (the Default Skin's), initialized or changed by Select (the
// named set's), never while a frame asks for an image: Image and DefaultImageFor only read them.
class SkinSetSelection final
{
  public:
    // Borrows the built-in assets for the user skin folder and the Default Skin fallback. Their owner (wWinMain for
    // the game, the test itself in tests) is declared before this selection's owner, so they outlive it.
    explicit SkinSetSelection(const BuiltInAssets &assets);
    SkinSetSelection(const SkinSetSelection &) = delete;
    SkinSetSelection &operator=(const SkinSetSelection &) = delete;

    void Initialize(const std::wstring &savedName = L"Default Skin");
    [[nodiscard]] std::vector<std::wstring> AvailableNames() const;
    [[nodiscard]] const std::wstring &CurrentName() const noexcept;
    [[nodiscard]] std::uint64_t Revision() const noexcept;
    // Why the set cannot be used (the current one stays), or nothing.
    [[nodiscard]] std::optional<std::string> Select(const std::wstring &name);
    [[nodiscard]] std::filesystem::path Resolve(const std::filesystem::path &relativePath) const;
    [[nodiscard]] std::filesystem::path Image(std::string_view scene, std::string_view key) const;
    // The Default Skin's image for the same key as image (a path Image returned), or empty when image already is
    // the default one or no key names it. A skin image that does not decode falls back to it.
    [[nodiscard]] std::filesystem::path DefaultImageFor(const std::filesystem::path &image) const;
    // The state image of key (key.Hovered, key.Selected, ...) when it comes from the same skin as key's own image, or
    // empty. A skin that draws key itself but not its state does not borrow the Default Skin's state image, which was
    // made for the Default Skin's key image; the caller then shows key's own image.
    [[nodiscard]] std::filesystem::path StateImage(std::string_view scene, std::string_view key,
                                                   std::string_view state) const;

  private:
    [[nodiscard]] std::filesystem::path SkinsRoot() const;
    [[nodiscard]] std::filesystem::path DefaultsRoot() const;
    // The image table of the named set over the Default Skin.
    [[nodiscard]] SkinImages LoadImages(const std::wstring &name) const;

    const BuiltInAssets &assets_;
    std::wstring currentName_{L"Default Skin"};
    std::uint64_t revision_{};
    SkinImages defaultImages_; // The Default Skin's own table, the fallback of every set.
    SkinImages images_;        // The current set's.

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

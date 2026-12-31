#pragma once

#include "PhantomCore.h"

#include "App/SkinManifest.h"
#include "YOUMUAssets.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

// The selected skin set and its file table. The game client (YOUMUGame) owns one as a value member and lends it
// to the Scenes and views it creates, which never outlive it; Options changes it through Select.
// The tables are lazy caches: Initialize and Select only drop the current set's table, and the first Image,
// StateImage or DefaultImageFor after that reads it from disk once. The Default Skin's own table is read at its first
// use and kept. Resolve keeps each file's path the same way: a file is looked for once per chosen set.
class SkinSetSelection final
{
  public:
    // Borrows the built-in assets for the user skin folder and the Default Skin fallback. Their owner (wWinMain for
    // the game, the test itself in tests) is declared before this selection's owner, so they outlive it.
    explicit SkinSetSelection(const BuiltInAssets &assets) noexcept : assets_(assets) {}
    SkinSetSelection(const SkinSetSelection &) = delete;
    SkinSetSelection &operator=(const SkinSetSelection &) = delete;

    void Initialize(const std::wstring &savedName = L"Default Skin");
    [[nodiscard]] std::vector<std::wstring> AvailableNames() const;
    [[nodiscard]] const std::wstring &CurrentName() const noexcept;
    [[nodiscard]] std::uint64_t Revision() const noexcept;
    // Why the set cannot be used (the current one stays), or nothing.
    [[nodiscard]] std::optional<std::string> Select(const std::wstring &name);
    // The set's file at relativePath, or the Default Skin's when the set lacks it. A file added to the set's folder
    // after its first Resolve shows once the set is chosen again.
    [[nodiscard]] std::filesystem::path Resolve(const std::filesystem::path &relativePath) const;
    [[nodiscard]] std::filesystem::path Image(std::string_view scene, std::string_view key) const;
    // The hit sound skin.ini names under [HitSounds] for key (<mode id>.<name>), with the same fallbacks as Image, and
    // the Default Skin's also for a file of the set that does not decode. Each key is checked once per chosen set.
    [[nodiscard]] std::filesystem::path Sound(std::string_view key) const;
    // The Default Skin's image for the same key as image (a path Image returned), or empty when image already is
    // the default one or no key names it. A skin image that does not decode falls back to it.
    [[nodiscard]] std::filesystem::path DefaultImageFor(const std::filesystem::path &image) const;
    // The state image of key (key.Hovered, key.Selected, ...) when it comes from the same skin as key's own image, or
    // empty. A skin that draws key itself but not its state does not borrow the Default Skin's state image, which was
    // made for the Default Skin's key image; the caller then shows key's own image.
    [[nodiscard]] std::filesystem::path StateImage(std::string_view scene, std::string_view key,
                                                   std::string_view state) const;
    // How many image tables were read from disk so far (tests count the lazy reads).
    [[nodiscard]] std::uint64_t TableReads() const noexcept { return tableReads_; }

  private:
    [[nodiscard]] std::filesystem::path SkinsRoot() const;
    [[nodiscard]] std::filesystem::path DefaultsRoot() const;
    // The image table of the named set over the Default Skin.
    [[nodiscard]] SkinImages LoadImages(const std::wstring &name) const;
    // The current set's table and the Default Skin's, each read on first use.
    [[nodiscard]] const SkinImages &Current() const;
    [[nodiscard]] const SkinImages &Defaults() const;

    const BuiltInAssets &assets_;
    std::wstring currentName_{L"Default Skin"};
    std::uint64_t revision_{};
    // style-allow(mutable): lazy, dropped by Initialize and Select, read on the first const Image after that.
    mutable std::optional<SkinImages> images_;
    // style-allow(mutable): lazy, the Default Skin's own table, read on the first const DefaultImageFor.
    mutable std::optional<SkinImages> defaultImages_;
    // style-allow(mutable): lazy, dropped by Initialize and Select, each path filled by its first const Resolve after.
    mutable std::map<std::filesystem::path, std::filesystem::path> resolved_;
    // style-allow(mutable): lazy, dropped by Initialize and Select, each key filled by its first const Sound after.
    mutable std::map<std::string, std::filesystem::path, std::less<>> sounds_;
    // style-allow(mutable): counter, the table reads TableReads reports.
    mutable std::uint64_t tableReads_{};

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

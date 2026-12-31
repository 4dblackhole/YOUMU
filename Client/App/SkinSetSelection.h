#pragma once

#include "PhantomCore.h"

#include "App/SkinChoiceFile.h"
#include "App/SkinManifest.h"
#include "App/SkinPlaces.h"
#include "YOUMUAssets.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The skins in use: one for the whole game and others for the places of the skin tree (App/SkinTree.h) the player chose
// one for (Asset/Skins/skin.ini, App/SkinChoiceFile.h). An element's picture is looked for in the skin chosen for its
// place, then in the ones of the places above it, and last in the Default Skin; pictures that share a leaf all come from
// the first of these skins that has any of them, and the ones it lacks from the Default Skin.
// The game client (YOUMUGame) owns one as a value member and lends it to the Scenes and views it creates, which never
// outlive it; Options changes it through Select and Choose.
// The tables are lazy caches: Initialize and a change of the choices only drop them, and the first Image, Sound,
// StateImage or DefaultImageFor after that reads the table of each skin it asks from disk once. The Default Skin's own
// table is read at its first use and kept.
class SkinSetSelection final
{
  public:
    // Borrows the built-in assets for the user skin folder and the Default Skin fallback. Their owner (wWinMain for
    // the game, the test itself in tests) is declared before this selection's owner, so they outlive it.
    explicit SkinSetSelection(const BuiltInAssets &assets) : assets_(assets), file_(SkinsRoot() / L"skin.ini") {}
    SkinSetSelection(const SkinSetSelection &) = delete;
    SkinSetSelection &operator=(const SkinSetSelection &) = delete;

    // Reads the choices. savedName is the whole skin while the file names none (Option.ini named it before).
    void Initialize(const std::wstring &savedName = L"Default Skin");
    // Puts Initialize's savedName into the file when the file names no whole skin. Returns why it could not.
    [[nodiscard]] std::optional<std::string> KeepSavedName();
    [[nodiscard]] std::vector<std::wstring> AvailableNames() const;
    // The whole skin.
    [[nodiscard]] const std::wstring &CurrentName() const noexcept;
    // The usable skin chosen for each place; a place that is not here follows the one above it.
    [[nodiscard]] const SkinChoices &Choices() const noexcept { return chosen_; }
    // The skin chosen for the place itself; none when it follows the one above.
    [[nodiscard]] std::optional<std::wstring> ChosenFor(std::string_view place) const;
    // The skin in use for the place: its own, or the one of the nearest place above that has one.
    [[nodiscard]] std::wstring InUseFor(std::string_view place) const;
    [[nodiscard]] std::uint64_t Revision() const noexcept;
    // Chooses the whole skin; the places with a skin of their own keep it. Saved at once. Returns why it cannot be used
    // or saved (the current one stays), or nothing.
    [[nodiscard]] std::optional<std::string> Select(const std::wstring &name);
    // Chooses skins for places, or lets places follow the one above again, all in one save. Returns as Select does.
    [[nodiscard]] std::optional<std::string> Choose(std::span<const SkinChoiceChange> changes);
    [[nodiscard]] std::filesystem::path Image(std::string_view scene, std::string_view key) const;
    // The picture an element below `place` would show if `skin` were chosen for that place, or if the place followed
    // the one above it. Choices for places below it do not count: it shows what choosing the skin brings.
    [[nodiscard]] std::filesystem::path CandidateImage(std::string_view place, const std::optional<std::wstring> &skin,
                                                       std::string_view element) const;
    // The same for a sound, with Sound's check that it decodes.
    [[nodiscard]] std::filesystem::path CandidateSound(std::string_view place, const std::optional<std::wstring> &skin,
                                                       std::string_view element) const;
    // The places a skin can be chosen for: the ones of the Default Skin's elements.
    [[nodiscard]] SkinPlaces Places() const { return SkinPlaces(Defaults().paths); }
    // The sound skin.ini names for the key, found as Image finds a picture, and the Default Skin's also for a file that
    // does not decode. Each key is checked once per choice.
    [[nodiscard]] std::filesystem::path Sound(std::string_view section, std::string_view key) const;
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
    // Takes the file's choices whose skin is there and drops what was read for the former ones.
    void UseChoices();
    void TellUnknownPlaces() const;
    // A skin's table over the Default Skin and the Default Skin's own, each read on first use.
    [[nodiscard]] const SkinImages &Table(std::wstring_view name) const;
    [[nodiscard]] const SkinImages &Defaults() const;
    // The skins chosen for `place` and the places above it, in that order; the whole skin is the last.
    [[nodiscard]] std::vector<std::wstring_view> OrderFrom(std::string_view place) const;
    // The sound at path, or the Default Skin's for the element when that one does not decode.
    [[nodiscard]] std::filesystem::path Playable(std::string_view element, std::filesystem::path path) const;
    // The element's picture in the first of these skins that has a file for its leaf.
    [[nodiscard]] std::filesystem::path Find(std::string_view element, std::span<const std::wstring_view> order) const;

    const BuiltInAssets &assets_; // style-allow(reference-member): domain type: no anchor
    SkinChoiceFile file_;
    std::optional<std::string> fileProblem_; // Why Initialize could not read the file.
    std::wstring savedName_{L"Default Skin"};
    std::wstring currentName_{L"Default Skin"};
    SkinChoices chosen_;
    std::uint64_t revision_{};
    // style-allow(mutable): lazy, dropped by UseChoices, each skin read on the first const lookup that asks it after.
    mutable std::map<std::wstring, SkinImages, std::less<>> tables_;
    // style-allow(mutable): lazy, dropped by UseChoices, each element found by its first const Image after.
    mutable std::map<std::string, std::filesystem::path, std::less<>> images_;
    // style-allow(mutable): lazy, the Default Skin's own table, read on the first const DefaultImageFor.
    mutable std::optional<SkinImages> defaultImages_;
    // style-allow(mutable): lazy, dropped by UseChoices, each element filled by its first const Sound after.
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

#pragma once
#include "OptionsCategory.h"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

// What the window that mixes skins (SkinMixDialog) is about, without its nodes: the places, the one the player looks at,
// the skins to choose from and what each is called. The dialog changes it and its two sides read it.
class SkinMixModel final
{
  public:
    // context: the options panel's, which outlives its categories and so this.
    explicit SkinMixModel(OptionsContext &context) : context_(context), places_(context.Skin().Places()) {}
    SkinMixModel(const SkinMixModel &) = delete;
    SkinMixModel &operator=(const SkinMixModel &) = delete;

    // Reads which skins there are; ChoosePlace then lists them.
    void ReadSkins() { skins_ = context_->Skin().AvailableNames(); }
    void ChoosePlace(std::size_t place);

    [[nodiscard]] std::span<const SkinPlace> Places() const noexcept { return places_.All(); }
    [[nodiscard]] const SkinPlace &Place(const std::size_t index) const { return places_.All()[index]; }
    [[nodiscard]] std::size_t ChosenPlace() const noexcept { return place_; }
    [[nodiscard]] const std::vector<std::wstring> &Skins() const noexcept { return skins_; }
    // What the chosen place can take: each skin, and before them none, which follows the place above (not for the whole).
    [[nodiscard]] const std::vector<std::optional<std::wstring>> &Candidates() const noexcept { return candidates_; }

    [[nodiscard]] std::wstring NameOf(std::size_t place) const;
    // "Same as <the place above>".
    [[nodiscard]] std::wstring SameAs(std::size_t place) const;
    [[nodiscard]] std::optional<std::wstring> ChosenSkin(std::size_t place) const;
    [[nodiscard]] std::wstring SkinInUse(std::size_t place) const;
    // The skin the place shows while it follows.
    [[nodiscard]] std::wstring FollowedSkin(std::size_t place) const;

    [[nodiscard]] SkinChoiceChange Choice(std::size_t place, std::optional<std::wstring> skin) const;
    // What lets the chosen place and all below it follow again; the whole keeps its skin.
    [[nodiscard]] std::vector<SkinChoiceChange> ResetChoices() const;

  private:
    PhantomCore::Borrowed<OptionsContext> context_;
    const SkinPlaces places_;
    std::vector<std::wstring> skins_;
    std::vector<std::optional<std::wstring>> candidates_;
    std::size_t place_{};

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

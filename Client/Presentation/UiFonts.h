#pragma once
#include "PhantomCore.h"
#include "YOUMUAssets.h"

#include <algorithm>
#include <cstdint>
#include <string_view>

// Redesign typography (UI-02): Nunito for Latin captions, Noto Sans KR for
// text that contains Hangul/Kana/Han, and Barlow Semi Condensed for numbers.
// All three ship in the built-in asset pack with their OFL licences.
//
// The game client (YOUMUGame) owns one as a value member, built from the built-in assets it borrows, and lends it by
// const reference to the Scenes and views it creates, which are destroyed in Shutdown before any member. Tests make
// their own. Views ask for a face on every Update; each face is found once here and never changes.
// Each face is a Memory font that borrows its bytes from the executable's RCDATA pack (BuiltInAssets::Embedded), not
// a file of the pack cache, so a cache file removed during the run cannot take a face away. The executable's image
// owns those bytes for the whole process, longer than the renderer that keeps the fonts made from them.
class UiFonts final
{
  public:
    struct NumberFace
    {
        PhantomCore::TextFont font;
        std::uint16_t weight;
    };

    // Throws only when a face is missing from the pack, which the build makes.
    explicit UiFonts(const BuiltInAssets &assets)
        : latin_(BuiltIn(assets, L"assets\\fonts\\Nunito.ttf")),
          cjk_(BuiltIn(assets, L"assets\\fonts\\NotoSansKR.ttf")),
          numberExtraBoldItalic_(BuiltIn(assets, L"assets\\fonts\\BarlowSemiCondensed-ExtraBoldItalic.ttf")),
          numberBoldItalic_(BuiltIn(assets, L"assets\\fonts\\BarlowSemiCondensed-BoldItalic.ttf")),
          numberExtraBold_(BuiltIn(assets, L"assets\\fonts\\BarlowSemiCondensed-ExtraBold.ttf")),
          numberBold_(BuiltIn(assets, L"assets\\fonts\\BarlowSemiCondensed-Bold.ttf")),
          numberMedium_(BuiltIn(assets, L"assets\\fonts\\BarlowSemiCondensed-Medium.ttf")),
          textSet_{latin_, {{CjkFirst, CjkLast, cjk_}}}
    {
    }
    UiFonts(const UiFonts &) = delete;
    UiFonts &operator=(const UiFonts &) = delete;

    // Nunito has no CJK glyphs. Choose one face per string so a mixed title
    // never switches typefaces in the middle of a word.
    [[nodiscard]] static bool NeedsCjkFace(std::wstring_view text) noexcept
    {
        return std::ranges::any_of(text, [](wchar_t c) { return c >= CjkFirst; });
    }
    [[nodiscard]] PhantomCore::TextFont Text(std::wstring_view text = {}) const
    {
        return textSet_.For(text);
    }
    // The fixed-width face for error details and locations: a system font, not one of the built-in ones.
    [[nodiscard]] static PhantomCore::TextFont Code()
    {
        return {PhantomCore::TextFontSource::System, L"Consolas"};
    }
    // The same choice as a value, for a control style that picks its face whenever its text changes.
    [[nodiscard]] const PhantomCore::TextFontSet &TextSet() const noexcept { return textSet_; }
    // Barlow Semi Condensed ships as static faces; the returned weight is the
    // face's own weight so DirectWrite never synthesizes a bolder outline.
    [[nodiscard]] NumberFace Number(std::uint16_t weight, bool italic = true) const
    {
        if (italic)
            return weight >= 800 ? NumberFace{numberExtraBoldItalic_, 800} : NumberFace{numberBoldItalic_, 700};
        if (weight >= 800)
            return {numberExtraBold_, 800};
        if (weight >= 700)
            return {numberBold_, 700};
        return {numberMedium_, 500};
    }

    // The shipped faces, for the native inputs and the tests.
    [[nodiscard]] const PhantomCore::TextFont &Latin() const noexcept { return latin_; }
    [[nodiscard]] const PhantomCore::TextFont &Cjk() const noexcept { return cjk_; }
    [[nodiscard]] const PhantomCore::TextFont &NumberMedium() const noexcept { return numberMedium_; }

  private:
    // Hangul Jamo and everything above it (kana, Han, the supplementary planes) take the CJK face.
    static constexpr char32_t CjkFirst = 0x1100, CjkLast = 0x10FFFF;

    [[nodiscard]] static PhantomCore::TextFont BuiltIn(const BuiltInAssets &assets, const wchar_t *file)
    {
        return {PhantomCore::TextFontSource::Memory, {}, assets.Embedded(file)};
    }

    const PhantomCore::TextFont latin_;
    const PhantomCore::TextFont cjk_;
    const PhantomCore::TextFont numberExtraBoldItalic_;
    const PhantomCore::TextFont numberBoldItalic_;
    const PhantomCore::TextFont numberExtraBold_;
    const PhantomCore::TextFont numberBold_;
    const PhantomCore::TextFont numberMedium_;
    const PhantomCore::TextFontSet textSet_;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

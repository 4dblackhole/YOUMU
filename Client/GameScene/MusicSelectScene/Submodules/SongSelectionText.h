#pragma once
#include "Catalog/SongCatalog.h"
#include "Model/Submodules/NotationText.h"
#include "Presentation/DisplayText.h"
#include "Texts/Utf8Text.h"
#include <Windows.h>
#include <algorithm>
#include <cwctype>
#include <ranges>
#include <string_view>

namespace song_select
{
    [[nodiscard]] inline std::wstring DecodeDisplayText(const std::string_view value)
    {
        return utf8_text::ToDisplay(value);
    }

    [[nodiscard]] inline std::wstring DisplayLines(const std::vector<std::string> &values,
                                                  std::wstring_view fallback = display_text::NoValue)
    {
        std::wstring text;
        for (const auto &value : values)
        {
            if (value.empty()) continue;
            if (!text.empty()) text += L'\n';
            text += DecodeDisplayText(value);
        }
        return text.empty() ? std::wstring{fallback} : text;
    }

    // Song and chart texts are shown in the notation chosen in the options (NotationText).
    // A song without any name shows its YMM file name.
    [[nodiscard]] inline std::wstring SongTitle(const SongCatalogEntry &song, const TextNotation notation)
    {
        const auto title = NotationText(song.music.names, song.music.romanizedName, notation);
        return title.empty() ? song.metadataPath.stem().wstring() : DecodeDisplayText(title);
    }

    // Empty when the song names no artist.
    [[nodiscard]] inline std::wstring ArtistName(const SongCatalogEntry &song, const TextNotation notation)
    {
        return DecodeDisplayText(NotationText(song.music.artists, song.music.romanizedArtist, notation));
    }

    // The artist a line shows: a dash when the song names none.
    [[nodiscard]] inline std::wstring ShownArtist(std::wstring artist)
    {
        return artist.empty() ? std::wstring{display_text::NoValue} : std::move(artist);
    }

    [[nodiscard]] inline std::wstring SongArtist(const SongCatalogEntry &song, const TextNotation notation)
    {
        return ShownArtist(ArtistName(song, notation));
    }

    // Between the names a tooltip lists.
    inline constexpr const wchar_t *NameSeparator = L" · ";

    // Every notation of a block for the tooltip of a line that shows one: the first, the romanized one after it as in
    // the file, then the others.
    [[nodiscard]] inline std::wstring AllNames(const std::vector<std::string> &values, const std::string_view romanized)
    {
        std::wstring names;
        const auto add = [&names](const std::string_view name) {
            if (!name.empty())
                names += (names.empty() ? L"" : NameSeparator) + DecodeDisplayText(name);
        };
        bool romanizedAdded = false;
        for (const auto &value : values)
        {
            if (value.empty() || value == romanized)
                continue;
            add(value);
            if (!std::exchange(romanizedAdded, true))
                add(romanized);
        }
        return romanizedAdded ? names : DecodeDisplayText(romanized);
    }

    [[nodiscard]] inline std::size_t NameCount(const std::vector<std::string> &values, const std::string_view romanized)
    {
        const auto listed = std::ranges::count_if(
            values, [romanized](const auto &value) { return !value.empty() && value != romanized; });
        return static_cast<std::size_t>(listed) + (romanized.empty() ? 0 : 1);
    }

    // A chart without a name shows its YMP file name.
    [[nodiscard]] inline std::wstring PatternName(const SongCatalogPattern &pattern, const TextNotation notation)
    {
        const auto name = NotationText(pattern.pattern.name, pattern.pattern.romanizedName, notation);
        return name.empty() ? pattern.patternPath.stem().wstring() : DecodeDisplayText(name);
    }

    // One maker in the chosen notation; as written when they have no romanized name.
    [[nodiscard]] inline std::wstring MakerName(const PatternMaker &maker, const TextNotation notation)
    {
        return DecodeDisplayText(NotationText(maker.name, maker.romanized, notation));
    }

    // The representative (first) maker; empty when the chart names none.
    [[nodiscard]] inline std::wstring MakerName(const SongCatalogPattern &pattern, const TextNotation notation)
    {
        const auto &makers = pattern.pattern.makers;
        return makers.empty() ? std::wstring{} : MakerName(makers.front(), notation);
    }

    // Every maker in the chosen notation, for the tooltip of the line that shows the first. Makers are different
    // people, so each is named once.
    [[nodiscard]] inline std::wstring AllMakers(const SongCatalogPattern &pattern, const TextNotation notation)
    {
        std::wstring names;
        for (const auto &maker : pattern.pattern.makers)
        {
            const auto name = MakerName(maker, notation);
            if (!name.empty())
                names += (names.empty() ? L"" : NameSeparator) + name;
        }
        return names;
    }

    [[nodiscard]] inline std::wstring Lowercase(std::wstring value)
    {
        std::ranges::transform(value, value.begin(), [](const wchar_t character) {
            return static_cast<wchar_t>(std::towlower(character));
        });
        return value;
    }

    // One spelling for the characters Unicode keeps only for compatibility (NFKC): a full-width or raised digit is the
    // digit, half-width kana are kana. Text that is not valid UTF-16 stays as it is.
    [[nodiscard]] inline std::wstring NormalizeSearchText(std::wstring value)
    {
        const int size = static_cast<int>(value.size());
        const bool plain = std::ranges::all_of(value, [](const wchar_t character) { return character < 0x80; });
        if (plain || IsNormalizedString(NormalizationKC, value.data(), size))
            return value;
        const int estimate = NormalizeString(NormalizationKC, value.data(), size, nullptr, 0);
        if (estimate <= 0) return value;
        std::wstring normalized(static_cast<std::size_t>(estimate), L'\0');
        const int length = NormalizeString(NormalizationKC, value.data(), size, normalized.data(), estimate);
        if (length <= 0) return value;
        normalized.resize(static_cast<std::size_t>(length));
        return normalized;
    }

    // What the search and the Tag filter compare: one spelling, without case.
    [[nodiscard]] inline std::wstring FoldSearchText(std::wstring value)
    {
        if (value.empty()) return value;
        value = NormalizeSearchText(std::move(value));
        const int length = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE,
                                        value.data(), static_cast<int>(value.size()), nullptr, 0,
                                        nullptr, nullptr, 0);
        if (length <= 0) return Lowercase(std::move(value));
        std::wstring folded(static_cast<std::size_t>(length), L'\0');
        if (!LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, value.data(),
                           static_cast<int>(value.size()), folded.data(), length, nullptr, nullptr, 0))
            return Lowercase(std::move(value));
        return folded;
    }

    [[nodiscard]] inline std::vector<std::wstring> SplitSearchTerms(std::wstring_view text)
    {
        constexpr std::wstring_view whitespace = L" \t\r\n\f\v\u3000";
        std::vector<std::wstring> terms;
        auto begin = text.find_first_not_of(whitespace);
        while (begin != std::wstring_view::npos)
        {
            const auto end = text.find_first_of(whitespace, begin);
            terms.push_back(FoldSearchText(std::wstring{text.substr(begin, end - begin)}));
            begin = end == std::wstring_view::npos ? end : text.find_first_not_of(whitespace, end);
        }
        return terms;
    }

    // Each value decoded and folded for comparison (FoldSearchText), in order.
    [[nodiscard]] inline std::vector<std::wstring> FoldTexts(const std::vector<std::string> &values)
    {
        std::vector<std::wstring> folded;
        folded.reserve(values.size());
        for (const auto &value : values)
            folded.push_back(FoldSearchText(DecodeDisplayText(value)));
        return folded;
    }
} // namespace song_select

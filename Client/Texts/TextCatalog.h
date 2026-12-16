#pragma once

#include "PhantomCore.h"
#include "Submodules/LanguageFile.h"

#include <array>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

enum class Language : std::uint8_t
{
    Korean,
    English,
    Japanese,
};

// Each language's code: Option.ini's Language value, the language file's name (<code>.ini) and the log's word. In
// the order of TextCatalog's files.
inline constexpr std::array<std::pair<Language, std::string_view>, 3> LanguageCodes{{
    {Language::Korean, "ko"},
    {Language::English, "en"},
    {Language::Japanese, "ja"},
}};
// The language's code; empty for a value that names no language.
[[nodiscard]] constexpr std::string_view LanguageCode(const Language language) noexcept
{
    for (const auto &[known, code] : LanguageCodes)
        if (known == language)
            return code;
    return {};
}
// The language with this code, or nothing.
[[nodiscard]] constexpr std::optional<Language> LanguageOfCode(const std::string_view code) noexcept
{
    for (const auto &[language, known] : LanguageCodes)
        if (known == code)
            return language;
    return std::nullopt;
}

struct LanguageProfile
{
    Language language{};
    std::wstring_view displayName;
    PhantomCore::TextFont font;
};

class BuiltInAssets;

class TextCatalog final
{
  public:
    // Reads <user asset root>/Languages; assets is read only here.
    explicit TextCatalog(const BuiltInAssets &assets);
    explicit TextCatalog(const std::filesystem::path &languageDirectory);
    TextCatalog(const TextCatalog &) = delete;
    TextCatalog &operator=(const TextCatalog &) = delete;
    // Strings are immutable for this catalog's lifetime. Views may retain
    // them until the owning game shuts down.
    // Captions use English; classified explanations use the selected language.
    [[nodiscard]] std::wstring_view Get(std::string_view key) const noexcept;
    // Explicit reads inspect the original pack, independent of the UI role.
    [[nodiscard]] std::wstring_view Get(Language language, std::string_view key) const noexcept;
    [[nodiscard]] std::span<const std::string> Diagnostics() const noexcept;
    template <typename... Args> std::wstring Format(std::string_view key, Args &&...args) const
    {
        return std::vformat(Get(key), std::make_wformat_args(args...));
    }
    [[nodiscard]] Language CurrentLanguage() const noexcept;
    [[nodiscard]] std::uint64_t Revision() const noexcept;
    [[nodiscard]] const LanguageProfile &CurrentProfile() const noexcept;
    [[nodiscard]] std::span<const LanguageProfile> Languages() const noexcept;
    void SetLanguage(Language language) noexcept;
    void ApplyFont(PhantomCore::TextVisualComponent &text) const;

  private:
    // The built-in English pack, the last fallback of every key; parsed once per catalog.
    TranslationEntries english_;
    std::array<LanguageFile, 3> files_;
    std::array<LanguageProfile, 3> profiles_;
    std::vector<std::string> diagnostics_;
    Language language_{Language::Korean};
    std::uint64_t revision_{};

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

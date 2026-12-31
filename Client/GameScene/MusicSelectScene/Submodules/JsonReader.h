#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>

// Reads the small fixed-schema JSON files of song select (the converter's result, collection files) from UTF-8
// text. Strict JSON: no comments or trailing commas; strings are valid UTF-8 without lone surrogates.
// A syntax error, or the caller's own refusal (Fail), makes the reader fail: every later call reads nothing and
// returns an empty value, so a caller reads its whole schema and checks Failed() once at the end.
class JsonReader final
{
  public:
    // Borrows the text, which must outlive the reader.
    explicit JsonReader(std::string_view text) noexcept : input_(text) {}
    explicit JsonReader(const char *text) noexcept : input_(text) {}
    // A temporary string would end before the reader does.
    explicit JsonReader(std::string &&) = delete;

    // {"key": value, ...}: member(key) reads each value. A key given twice fails.
    template <typename Member> void Object(Member member)
    {
        Require('{');
        if (Take('}'))
            return;
        std::unordered_set<std::string> keys;
        do
        {
            const auto key = String();
            if (!keys.insert(key).second)
                Fail();
            Require(':');
            member(key);
        } while (Take(','));
        Require('}');
    }
    // [value, ...]: element() reads each value.
    template <typename Element> void Array(Element element)
    {
        Require('[');
        if (Take(']'))
            return;
        do
            element();
        while (Take(','));
        Require(']');
    }
    [[nodiscard]] std::string String();
    // A non-negative integer without sign, fraction or exponent.
    [[nodiscard]] std::uint64_t Unsigned();
    // true, false or null, as given.
    void Literal(std::string_view word);
    // Any one value; nesting deeper than 32 fails.
    void Skip();
    // Only whitespace may remain.
    void End();
    void Fail() noexcept;
    [[nodiscard]] bool Failed() const noexcept
    {
        return failed_;
    }

  private:
    void Whitespace() noexcept;
    bool Take(char value) noexcept;
    void Require(char value) noexcept;
    std::uint32_t Hex();
    void SkipValue(unsigned depth);
    void SkipNumber();

    // style-allow(reference-member): one call: the text the reading call holds
    std::string_view input_; // What is still unread; empty once the reader failed.
    bool failed_{};
};

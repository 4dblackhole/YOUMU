#include "../TestFailureReporting.h"
#include "Utf8/Utf8.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <random>
#include <string>
#include <vector>

// utf8:: is checked against Win32's own conversions (MultiByteToWideChar / WideCharToMultiByte with CP_UTF8), which it replaces:
// the same value for every input, valid or not, so no text converts differently than before.
namespace
{
    int failures = 0;
    void Check(const bool condition, const std::string &what)
    {
        if (condition)
            return;
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
    }
    std::string Hex(const std::string_view text)
    {
        std::string result;
        char digits[4]{};
        for (const unsigned char byte : text)
        {
            std::snprintf(digits, sizeof digits, "%02X ", byte);
            result += digits;
        }
        return result;
    }
    std::string Hex(const std::wstring_view text)
    {
        std::string result;
        char digits[8]{};
        for (const wchar_t unit : text)
        {
            std::snprintf(digits, sizeof digits, "%04X ", static_cast<unsigned>(unit));
            result += digits;
        }
        return result;
    }

    std::optional<std::wstring> WinToWide(const std::string_view text, const bool strict)
    {
        if (text.empty())
            return std::wstring{};
        const DWORD flags = strict ? MB_ERR_INVALID_CHARS : 0;
        const int size = static_cast<int>(text.size());
        const int length = MultiByteToWideChar(CP_UTF8, flags, text.data(), size, nullptr, 0);
        if (length <= 0)
            return std::nullopt;
        std::wstring result(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, flags, text.data(), size, result.data(), length);
        return result;
    }
    std::optional<std::string> WinToUtf8(const std::wstring_view text, const bool strict)
    {
        if (text.empty())
            return std::string{};
        const DWORD flags = strict ? WC_ERR_INVALID_CHARS : 0;
        const int size = static_cast<int>(text.size());
        const int length = WideCharToMultiByte(CP_UTF8, flags, text.data(), size, nullptr, 0, nullptr, nullptr);
        if (length <= 0)
            return std::nullopt;
        std::string result(static_cast<std::size_t>(length), '\0');
        WideCharToMultiByte(CP_UTF8, flags, text.data(), size, result.data(), length, nullptr, nullptr);
        return result;
    }

    constexpr int ShownMismatches = 8;
    int mismatches = 0;
    long inputs = 0;

    void CompareNarrow(const std::string &text)
    {
        ++inputs;
        const auto strict = WinToWide(text, true);
        const auto lossy = WinToWide(text, false);
        const bool same = utf8::ToWide(text) == strict && utf8::ToWideLossy(text) == lossy &&
                          utf8::IsValid(text) == strict.has_value();
        if (same)
            return;
        if (mismatches++ < ShownMismatches)
            std::fprintf(stderr, "UTF-8 differs from Win32: %s\n", Hex(text).c_str());
    }
    void CompareWide(const std::wstring &text)
    {
        ++inputs;
        const bool same = utf8::ToUtf8(text) == WinToUtf8(text, true) && utf8::ToUtf8Lossy(text) == WinToUtf8(text, false);
        if (same)
            return;
        if (mismatches++ < ShownMismatches)
            std::fprintf(stderr, "UTF-16 differs from Win32: %s\n", Hex(text).c_str());
    }

    // Every text of up to three of these bytes (and four of the first ones), then random texts: the bytes that start,
    // continue, overlong, surrogate and out-of-range sequences, where each decoder could end an invalid part differently.
    void CompareUtf8WithWin32()
    {
        const std::vector<std::string> named = {
            "", "a", "\xEF\xBB\xBF" "bom", "\xC0\x80", "\xC1\xBF", "\xE0\x80\x80", "\xF0\x80\x80\x80", "\xED\xA0\x80",
            "\xED\xBF\xBF", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\xF8\x88\x80\x80\x80", "\xFF", "\xC3", "\xE2\x82",
            "\xF0\x9F\x98", "\xF0\x9F\x98\x80", std::string("a\0b", 3), "\x80", "\xBF", "\xE2\x28\xA1", "\xF0\x28\x8C\xBC",
            "\xF0\x90\x28\xBC", "\xC2\x41", "\xED\x95\x9C\xEA\xB8\x80"};
        for (const auto &text : named)
            CompareNarrow(text);
        const unsigned char bytes[] = {0x00, 0x41, 0x7F, 0x80, 0x8F, 0x90, 0x9F, 0xA0, 0xBF, 0xC0, 0xC1, 0xC2, 0xDF,
                                       0xE0, 0xE1, 0xEC, 0xED, 0xEE, 0xEF, 0xF0, 0xF1, 0xF3, 0xF4, 0xF5, 0xF8, 0xFF};
        constexpr std::size_t FourByteLeads = 14;
        for (const unsigned char a : bytes)
            for (const unsigned char b : bytes)
                for (const unsigned char c : bytes)
                {
                    CompareNarrow({static_cast<char>(a), static_cast<char>(b), static_cast<char>(c)});
                    CompareNarrow({static_cast<char>(a), static_cast<char>(b)});
                    for (std::size_t d = 0; d < FourByteLeads; ++d)
                        CompareNarrow({static_cast<char>(a), static_cast<char>(b), static_cast<char>(c), static_cast<char>(bytes[d + 12])});
                }
        constexpr int RandomTexts = 200000;
        std::mt19937 random(12345);
        for (int i = 0; i < RandomTexts; ++i)
        {
            std::string text(1 + random() % 12, '\0');
            for (auto &byte : text)
            {
                // Any byte, or a continuation byte, or a lead byte.
                const unsigned kind = random() % 6;
                const unsigned value = kind < 2 ? random() % 256 : (kind < 4 ? 0x80 + random() % 64 : 0xC0 + random() % 56);
                byte = static_cast<char>(value);
            }
            CompareNarrow(text);
        }
        // A long text converts in one piece.
        std::string big;
        for (int i = 0; i < 1'000'000; ++i)
            big += "\xED\x95\x9C";
        CompareNarrow(big);
    }

    void CompareUtf16WithWin32()
    {
        const wchar_t units[] = {0, 0x41, 0x7F, 0x80, 0x7FF, 0x800, 0xD7FF, 0xD800, 0xDBFF, 0xDC00, 0xDFFF, 0xE000, 0xFEFF, 0xFFFD, 0xFFFF};
        for (const wchar_t a : units)
            for (const wchar_t b : units)
                for (const wchar_t c : units)
                {
                    CompareWide({a});
                    CompareWide({a, b});
                    CompareWide({a, b, c});
                }
        constexpr int RandomTexts = 200000;
        std::mt19937 random(54321);
        for (int i = 0; i < RandomTexts; ++i)
        {
            std::wstring text(1 + random() % 8, L'\0');
            for (auto &unit : text)
            {
                // Mostly surrogates, where pairs and lone halves differ.
                const unsigned value = (random() % 3 != 0) ? (0xD800 + random() % 0x800) : (random() % 0x10000);
                unit = static_cast<wchar_t>(value);
            }
            CompareWide(text);
        }
        CompareWide(std::wstring(1'000'000, L'\x4E2D'));
    }

    void TestValues()
    {
        Check(utf8::ToWide("") == std::optional<std::wstring>{L""}, "An empty text converts to an empty one.");
        Check(utf8::ToWide("\xED\x95\x9C\xEA\xB8\x80") == std::optional<std::wstring>{L"\xD55C\xAE00"}, "Korean converts.");
        Check(utf8::ToWide("\xF0\x9F\x98\x80") == std::optional<std::wstring>{L"\xD83D\xDE00"}, "A character outside the BMP gives a surrogate pair.");
        Check(!utf8::ToWide("\xC3\x28").has_value(), "Broken UTF-8 gives nothing.");
        Check(utf8::ToWideLossy("a\xFF" "b") == L"a\xFFFD" "b", "Broken UTF-8 becomes U+FFFD in the lossy conversion.");
        Check(utf8::ToWideOr("\xFF", L"?") == L"?", "Broken UTF-8 gives the stand-in.");
        Check(utf8::ToWideOr("ok", L"?") == L"ok", "A good text gives itself.");
        Check(utf8::ToUtf8(L"\xD83D\xDE00") == std::optional<std::string>{"\xF0\x9F\x98\x80"}, "A surrogate pair gives one 4-byte character.");
        Check(!utf8::ToUtf8(L"\xD83D").has_value(), "A lone surrogate gives nothing.");
        Check(utf8::ToUtf8Lossy(L"a\xDC00" "b") == "a\xEF\xBF\xBD" "b", "A lone surrogate becomes U+FFFD in the lossy conversion.");
    }

    void TestPaths()
    {
        namespace fs = std::filesystem;
        const fs::path korean = fs::path(L"Songs") / L"\xD55C\xAE00 \x2014 a.ymp";
        const std::string text = "Songs/\xED\x95\x9C\xEA\xB8\x80 \xE2\x80\x94 a.ymp";
        Check(utf8::GenericPathToUtf8(korean) == std::optional<std::string>{text}, "A path gives UTF-8 with '/' separators.");
        Check(utf8::GenericPathToUtf8Lossy(korean) == text, "The lossy conversion of a path gives the same text.");
        Check(utf8::PathToUtf8Lossy(korean) == "Songs\\\xED\x95\x9C\xEA\xB8\x80 \xE2\x80\x94 a.ymp", "A path keeps its own separators.");
        Check(utf8::PathFromUtf8(text) == std::optional<fs::path>{fs::path(L"Songs/\xD55C\xAE00 \x2014 a.ymp")}, "UTF-8 gives the path.");
        Check(!utf8::PathFromUtf8("a\xFF.ymp").has_value(), "Broken UTF-8 gives no path.");
        Check(utf8::PathFromUtf8Lossy("a\xFF.ymp") == fs::path(L"a\xFFFD.ymp"), "The lossy conversion gives a path with U+FFFD.");
        // A file name may hold a lone surrogate: a message still gets a text (std::filesystem's own would throw).
        const fs::path lone(L"x\xD800.ymp");
        Check(!utf8::GenericPathToUtf8(lone).has_value(), "A name with a lone surrogate has no UTF-8 form.");
        Check(utf8::GenericPathToUtf8Lossy(lone) == "x\xEF\xBF\xBD.ymp", "A message names it with U+FFFD.");
        Check(utf8::PathToUtf8Lossy(fs::path{}).empty(), "An empty path is an empty text.");
    }
}

int main()
{
    ReportTestFailuresWithoutWindows();
    TestValues();
    TestPaths();
    CompareUtf8WithWin32();
    CompareUtf16WithWin32();
    Check(mismatches == 0, std::to_string(mismatches) + " of " + std::to_string(inputs) + " texts convert differently from Win32.");
    std::printf("Utf8Tests: %ld texts compared with Win32, %d mismatches, %d failures.\n", inputs, mismatches, failures);
    return failures == 0 ? 0 : EXIT_FAILURE;
}

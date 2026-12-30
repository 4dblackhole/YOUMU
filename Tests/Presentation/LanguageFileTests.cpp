#include "Texts/EditorScene/EditorTexts.h"
#include "Texts/GameScene/YOUMULogoScene/LogoTexts.h"
#include "Texts/GameScene/ResultScene/ResultTexts.h"
#include "Texts/GameScene/MusicSelectScene/MusicSelectTexts.h"
#include "Texts/TextCatalog.h"
#include "Presentation/DisplayText.h"
#include "Texts/Submodules/ExplanationKeys.h"
#include "ScopedTestFolder.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <type_traits>
#include "../TestFailureReporting.h"

namespace
{

    void Check(bool value, const char *message)
    {
        if (!value)
            throw std::runtime_error(message);
    }
    void Write(const std::filesystem::path &path, std::string_view bytes)
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!out)
            throw std::runtime_error("Could not write the isolated language fixture.");
    }
    void Parser()
    {
        const auto parsed = ParseLanguageFile("\xEF\xBB\xBF[Logo]\r\nStart=\"시작 😀\"\r\n"
                                                 R"ini(Options="  Options; # = \"quoted\"\nnext\tline\\  "
)ini"
                                                 "Exit=\"\"\nStart=duplicate\nBroken=\"unterminated\nEditor=Editor",
                                                 "fixture");
        Check(parsed.entries.at("Logo.Start") == L"시작 😀" && parsed.entries.at("Logo.Editor") == L"Editor" &&
                  parsed.entries.at("Logo.Exit").empty(),
              "BOM/UTF-8/CRLF/empty values must be supported.");
        Check(parsed.entries.at("Logo.Options") == L"  Options; # = \"quoted\"\nnext\tline\\  ",
              "Quoted escapes, delimiters and edge whitespace must round-trip.");
        Check(parsed.diagnostics.size() == 2, "Only duplicate and malformed entries must be diagnosed.");
        const auto escapes = ParseLanguageFile(R"ini([Logo]
Start="a\rb"
Exit="\q"
Editor="\"
)ini", "escapes");
        Check(escapes.entries.at("Logo.Start") == L"a\rb" && !escapes.entries.contains("Logo.Exit") &&
                  !escapes.entries.contains("Logo.Editor"),
              "A carriage return escape reads; an unknown or cut escape is refused.");
        Check(escapes.diagnostics.size() == 2, "Each refused escape is diagnosed.");
        const auto invalid = ParseLanguageFile("[Logo]\nStart=\xFF", "invalid UTF-8");
        Check(invalid.entries.empty() && !invalid.diagnostics.empty(), "Invalid UTF-8 must not enter UI text.");
        auto formats =
            ParseLanguageFile("[Pause]\nresumeValueFormat=\"{999999999999999999999999999999999999} s\"\n", "overflow");
        ValidateTranslations(formats, {{"Pause.resumeValueFormat", L"{:.1f}s"}});
        Check(formats.entries.empty(), "An overflowing argument index must fall back safely.");
    }
    void Catalog(const std::filesystem::path &directory)
    {
        TextCatalog empty(directory);
        Check(Logo(empty).menu[0] == L"Game Start" && Editor(empty).save == L"Save" &&
                  MusicSelect(empty).sortModes[3] == L"Base BPM",
              "Missing Korean and English files must use built-in English for every screen.");
        Check(empty.Get("MusicSelect.notesLabel") == L"Notes",
              "Older language packs must retain an English fallback for a label they lack.");
        Write(directory / "en.ini", "[Logo]\nOptions=Preferences\n");
        Write(directory / "ko.ini", "[Logo]\nStart=\"직접 시작\"\nExit=\"\"\n"
                                    "[Pause]\nresumeValueFormat=\"{:d} s\"\n"
                                    "[Result]\nnoteCounts=\"Pending {2} / total {0} / done {1}\"\n"
                                    "[Unknown]\nkey=ignored\n");
        TextCatalog catalog(directory);
        const auto logo = Logo(catalog);
        const auto original = catalog.Get(Language::Korean, "Logo.Start");
        Check(logo.menu[0] == L"Game Start" && logo.menu[1] == L"Editor" && logo.menu[2] == L"Preferences",
              "UI uses English while explicit pack reads preserve custom translated entries.");
        Check(logo.menu[3] == L"Exit" && original == L"직접 시작",
              "UI uses English while explicit pack reads preserve custom translated entries.");
        Check(catalog.Get(Language::Korean, "Pause.resumeValueFormat") == L"{:.1f}s" &&
                  catalog.Diagnostics().size() == 2,
              "Incompatible format types and unknown keys must not replace defaults.");
        const int total = 12, done = 5, pending = 7;
        Check(std::vformat(catalog.Get(Language::Korean, "Result.noteCounts"), std::make_wformat_args(total, done, pending)) ==
                  L"Pending 7 / total 12 / done 5",
              "Translations may reorder existing arguments by index.");
        const auto revision = catalog.Revision();
        catalog.SetLanguage(Language::English);
        catalog.SetLanguage(Language::English);
        Check(catalog.Revision() == revision + 1 && Logo(catalog).menu[0] == L"Game Start" &&
                  original == L"직접 시작",
              "Switching languages must retain previous string-view lifetimes.");
        Write(directory / "ko.ini", "[Logo]\nStart=\"다음 실행\"\n");
        catalog.SetLanguage(Language::Korean);
        Check(catalog.Get(Language::Korean, "Logo.Start") == L"직접 시작" && Logo(catalog).menu[0] == L"Game Start",
              "File I/O must not occur during text lookup or language switching.");
        const TextCatalog restarted(directory);
        Check(restarted.Get(Language::Korean, "Logo.Start") == L"다음 실행", "A new catalog must read replaced language files.");
        Write(directory / "ko.ini", "[Logo]\nStart=\xFF");
        const TextCatalog corrupt(directory);
        Check(Logo(corrupt).menu[0] == L"Game Start", "A corrupt Korean pack must still fall back to English.");
    }
} // namespace
int main()
{
    ReportTestFailuresWithoutWindows();
    try
    {
        static_assert(!std::is_copy_constructible_v<TextCatalog>);
        Parser();
        const ScopedTestFolder fixture(std::filesystem::absolute("build/obj/LanguageFileTests/Fixtures"), L"run");
        const auto &directory = fixture.Path();
        Catalog(directory);
        TextCatalog shipped("Client/Texts/Languages");
        Check(shipped.Diagnostics().empty() && shipped.Languages().size() == 3 && Logo(shipped).menu[0] == L"Game Start",
              "All three packs parse while UI captions use English.");
        const auto japanese = ReadLanguageFile("Client/Texts/Languages/ja.ini");
        for (const auto key : ExplanationTextKeys)
            Check(japanese.entries.contains(std::string(key)), "Japanese must cover every classified explanation key.");
        for (const auto language : {Language::Korean, Language::English, Language::Japanese})
        {
            shipped.SetLanguage(language);
            Check(shipped.Get("Options.title") == L"Options" && shipped.Get("Editor.menuSave") == L"Save" &&
                      shipped.Get("Result.errorAxis") == L"Error (ms)",
                  "Titles, action captions and numeric-axis labels must remain English.");
            Check(shipped.Get("Options.saveError") == shipped.Get(language, "Options.saveError") &&
                      shipped.Get("MusicSelect.patternErrorPrefix") == shipped.Get(language, "MusicSelect.patternErrorPrefix"),
                  "Explanations and error notices use the selected language.");
            for (const auto key : ExplanationTextKeys)
                Check(shipped.Get(key) == shipped.Get(language, key), "Every explanation key uses the selected language.");
        }
        // The names of the ways of playing are not translated: they are in en.ini only.
        for (const auto *file : {"Client/Texts/Languages/ko.ini", "Client/Texts/Languages/ja.ini"})
            Check(std::ranges::none_of(ReadLanguageFile(file).entries,
                                       [](const auto &entry) { return entry.first.starts_with("DifficultyStyles."); }),
                  "A way of playing has one name, in en.ini only.");
        // Screen words the code reads from the table (not written in code) are all there, in every language.
        shipped.SetLanguage(Language::Korean);
        for (const auto key : {"Common.millisecondsSuffix", "Common.bpmSuffix", "Common.multiplierSuffix", "Common.percentSuffix", "MusicSelect.baseBpmLabel",
                               "MusicSelect.notesLabel", "MusicSelect.modeLabel", "Volume.master", "Volume.music",
                               "Volume.effects", "Options.widthLetter", "Options.heightLetter", "Options.xLetter",
                               "Options.yLetter", "Keys.escape", "Keys.enter", "Keys.openOptions", "Ranks.Y",
                                   "Ranks.SS",
                               "Ranks.F", "Keys.save", "Keys.undo", "Keys.redo", "Keys.copy", "Keys.paste",
                                   "Keys.pasteWithBlanks",
                               "Keys.findReplace", "Tooltips.chartBy", "Editor.delayType"})
            Check(!shipped.Get(key).empty(),
                  "Every screen word the code reads has a text in the table.");
        Check(shipped.Format("Keys.eitherFormat", shipped.Get("Keys.escape"),
              shipped.Get("Keys.enter")) == L"Esc / Enter",
              "Two shortcuts of one button are written from the table.");
        Check(shipped.Format("MusicSelect.bpmRangeFormat", std::wstring(L"120-180")) == L"BPM 120-180",
              "The BPM range hint is written from the table.");
        // The shared marks and the signed milliseconds every screen writes.
        const auto ms = shipped.Get(display_text::MillisecondsSuffixKey);
        Check(display_text::SignedMilliseconds(5, ms) == L"+5 ms" &&
              display_text::SignedMilliseconds(-3, ms) == L"\u22123 ms",
              "Later is +, earlier a typographic minus, with the table's unit.");
        Check(display_text::SignedMilliseconds(0, ms) == L"0 ms" && display_text::SignedInteger(-12) == L"\u221212",
              "Zero has no sign.");
        Check(display_text::UnitOf(ms) == L"ms" && display_text::UnitOf(L"") == L"" &&
              display_text::NoValue == L"\u2014",
              "A unit written apart drops the suffix's space; a missing value is a dash.");
        {
            // Screens read texts many times a frame: timed and printed (caption, explanation and missing keys).
            constexpr std::array keys{"Options.title", "Options.saveError", "Keys.escape", "Result.timing",
                                      "MusicSelect.noDifficulties", "Pause.preparing", "No.suchKey"};
            constexpr int Reads = 700'000;
            std::size_t length = 0;
            const auto begin = std::chrono::steady_clock::now();
            for (int read = 0; read < Reads; ++read)
                length += shipped.Get(keys[static_cast<std::size_t>(read) % keys.size()]).size();
            const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - begin;
            std::cout << "perf: " << Reads << " text reads: " << spent.count() << " ms\n";
            Check(length > 0 && shipped.Get("No.suchKey").empty(), "Known keys give texts and an unknown key none.");
        }
        std::cout
            << "UTF-8 language files, English fallback, format validation and immutable catalog ownership passed.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

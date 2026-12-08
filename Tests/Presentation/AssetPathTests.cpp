#include "App/OptionSettings.h"
#include "Presentation/UiFonts.h"
#include "TestAssets.h"
#include "YOUMUAssets.h"

#include <Windows.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <stdexcept>
#include <vector>
#include "../TestFailureReporting.h"

namespace
{
    void Check(bool condition, const char *message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    // The built-in fonts come from the executable's own image, byte for byte the files the pack cache holds, so a
    // cache file removed during a run cannot take a face away. The shared cache itself is not touched here.
    void CheckEmbeddedFonts(const BuiltInAssets &assets)
    {
        const std::filesystem::path relative = L"assets\\fonts\\NotoSansKR.ttf";
        const std::span<const std::byte> embedded = assets.Embedded(relative);
        MEMORY_BASIC_INFORMATION region{};
        Check(VirtualQuery(embedded.data(), &region, sizeof(region)) != 0, "The embedded font must be in memory.");
        Check(region.AllocationBase == GetModuleHandleW(nullptr),
              "The embedded font must be the executable's own bytes.");
        std::ifstream cached(assets.Resolve(relative), std::ios::binary);
        const std::vector<char> file{std::istreambuf_iterator<char>(cached), std::istreambuf_iterator<char>()};
        const bool same = std::ranges::equal(embedded, file, [](std::byte left, char right)
                                             { return left == static_cast<std::byte>(right); });
        Check(!embedded.empty() && same, "The embedded font must match the pack's font file.");
        Check(assets.Embedded(L"assets/fonts/NotoSansKR.ttf").data() == embedded.data(),
              "Either separator must name the same embedded file.");

        const UiFonts fonts{assets};
        Check(fonts.Cjk().source == PhantomCore::TextFontSource::Memory && fonts.Cjk().bytes.data() == embedded.data(),
              "The UI fonts must borrow the executable's bytes rather than name a cache file.");
        bool missingThrows = false;
        try
        {
            static_cast<void>(assets.Embedded(L"assets\\fonts\\Missing.ttf"));
        }
        catch (const std::runtime_error &)
        {
            missingThrows = true;
        }
        Check(missingThrows, "A file the pack does not have must be refused.");
    }
} // namespace

int wmain(int argc, wchar_t *argv[])
{
    ReportTestFailuresWithoutWindows();
    try
    {
        if (argc != 3)
            throw std::runtime_error("Expected asset root and executable directory arguments.");
        const std::filesystem::path expectedAssets(argv[1]);
        const std::filesystem::path expectedExecutable(argv[2]);

        // The test owns its built-in assets the way wWinMain does and lends them to the options below.
        const BuiltInAssets assets = InstallTestAssets();
        Check(assets.ExecutableDirectory() == expectedExecutable,
              "Executable location must be independent of the working directory.");
        Check(FindExecutableDirectory() == expectedExecutable,
              "The log's own query must find the same executable folder.");
        Check(assets.UserAssetRoot() == expectedAssets && FindUserAssetRoot(expectedExecutable) == expectedAssets,
              "Development/deployment selection must follow executable-relative paths.");
        Check(assets.UserSongsRoot() == expectedAssets / L"Songs", "Songs must use the selected asset root.");
        Check(OptionSettings::NextToExecutable(assets) == expectedExecutable / L"Option.ini",
              "Option.ini must remain beside the executable in both environments.");
        {
            std::ofstream ini(expectedExecutable / L"Option.ini", std::ios::binary);
            ini << "[General]\nSongsPath=../customSongs\n";
        }
        OptionSettings options(OptionSettings::NextToExecutable(assets), assets);
        std::string error;
        error = options.Load().value_or(std::string{});
        Check(error.empty(), error.c_str());
        Check(options.SongsRoot() == (expectedExecutable / L"../customSongs").lexically_normal(),
              "Configured relative Songs paths must stay executable-relative after moving the executable.");
        auto values = options.Values();
        values.songsPath.clear();
        Check(!options.Save(values) && options.SongsRoot() == assets.UserSongsRoot(),
              "Restoring the default Songs folder must reuse the development/deployment asset rule.");
        Check(assets.ResolveDefaultSkin(L"path-test.dat") == expectedAssets / L"Skins/Default Skin/path-test.dat",
              "External default skins must use the same root as Songs.");
        CheckEmbeddedFonts(assets);
        std::cout << "Asset paths and Option.ini location passed.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

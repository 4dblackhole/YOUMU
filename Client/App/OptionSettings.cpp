#include "OptionSettings.h"
#include "App/FileAccess.h"
#include "YOUMUAssets.h"
#include "Mode/PlayGameModeFactory.h"
#include "Utf8/Utf8.h"
#include <algorithm>

#include <Windows.h>

#include <cctype>
#include <charconv>
#include <format>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace PhantomCore;

namespace
{
    // The Windows display languages that pick a game language by default; any other picks English.
    constexpr std::array<std::pair<int, Language>, 2> DefaultLanguages{{
        {LANG_KOREAN, Language::Korean},
        {LANG_JAPANESE, Language::Japanese},
    }};
    OptionValues DefaultValues()
    {
        OptionValues values;
        values.language = Language::English;
        const LANGID display = PRIMARYLANGID(GetUserDefaultUILanguage());
        for (const auto &[windows, language] : DefaultLanguages)
            if (windows == display)
                values.language = language;
        return values;
    }
    std::string_view Trim(std::string_view value)
    {
        const auto begin = value.find_first_not_of(" \t\r\n");
        if (begin == std::string_view::npos) return {};
        const auto end = value.find_last_not_of(" \t\r\n");
        return value.substr(begin, end - begin + 1);
    }

    // Why a value cannot be used; empty when it can. A hand-edited Option.ini is expected to hold such values, so
    // they are reported as values, not thrown.
    using Problem = std::optional<std::string>;

    constexpr const char *InvalidUtf8 = "Option.ini contains invalid UTF-8.";
    constexpr const char *InvalidUnicode = "The option value is invalid Unicode.";
    constexpr const char *InvalidInteger = "The option must be an integer within its valid range.";

    // An option's values and their names in Option.ini.
    template <class Value, std::size_t Count> using NameTable = std::array<std::pair<Value, std::string_view>, Count>;
    // The value's name; empty for a value the file cannot name.
    template <class Value, std::size_t Count>
    std::optional<std::string_view> NameIn(const NameTable<Value, Count> &table, const Value value) noexcept
    {
        for (const auto &[known, name] : table)
            if (known == value)
                return name;
        return std::nullopt;
    }
    // The value with this name, or nothing.
    template <class Value, std::size_t Count>
    std::optional<Value> ValueIn(const NameTable<Value, Count> &table, const std::string_view name) noexcept
    {
        for (const auto &[value, known] : table)
            if (known == name)
                return value;
        return std::nullopt;
    }

    constexpr NameTable<WindowMode, 2> WindowModeNames{{
        {WindowMode::Windowed, "windowed"},
        {WindowMode::Borderless, "borderless"},
    }};
    std::optional<std::string_view> WindowModeName(const WindowMode mode)
    {
        return NameIn(WindowModeNames, mode);
    }
    std::optional<WindowMode> ReadWindowMode(const std::string_view value)
    {
        return ValueIn(WindowModeNames, value);
    }

    // WindowX and WindowY are read one at a time; either one alone leaves the other axis at 0.
    WindowPosition &PositionOf(OptionValues &values)
    {
        if (!values.windowPosition)
            values.windowPosition.emplace();
        return *values.windowPosition;
    }

    // The two position lines, or nothing while the mode's default placement is used.
    std::string WindowPositionLines(const OptionValues &values)
    {
        if (!values.windowPosition)
            return {};
        return "\r\nWindowX=" + std::to_string(values.windowPosition->x) + "\r\nWindowY=" +
               std::to_string(values.windowPosition->y);
    }

    // [Diagnostics] as Save writes it. These keys have no control in the options panel, so a comment line before each
    // says what it takes. Save rewrites the whole file, so comments typed by hand do not survive a save; Load skips a
    // line that starts with ';' or '#', but text after a value is part of the value. ASCII, so any editor reads it.
    std::string DiagnosticsSection(const OptionValues &values)
    {
        const auto flag = [](const bool on) { return on ? "1" : "0"; };
        const auto &graphics = values.graphics;
        return std::string("\r\n\r\n[Diagnostics]"
                           "\r\n; Read when the game starts. A comment needs a line of its own that starts with ; or #."
                           "\r\n; An invalid value is replaced by its default; the file as it was read is kept"
                           " as Option.ini.bad."
                           "\r\n; DeviceRemovedData: 0 off, 1 record the GPU's last finished work if the device is lost"
                           " (D3D12 DRED, a little slower). Default 0."
                           "\r\nDeviceRemovedData=") +
               flag(values.deviceRemovedData) +
               "\r\n; The keys below are crash experiments."
               " Builds made with /p:YoumuGraphicsSwitches=false ignore them."
               "\r\n; GraphicsValidation: 0 off, 1 D3D12 debug layer, 2 debug layer and GPU-based validation"
               " (much slower). Default 0."
               "\r\nGraphicsValidation=" +
               std::to_string(static_cast<int>(graphics.validation)) +
               "\r\n; GraphicsAdapter: Default (the default), WARP (software, slow), an adapter number from 0,"
               " or part of an adapter name."
               "\r\nGraphicsAdapter=" +
               GraphicsAdapterSetting(graphics) +
               "\r\n; AllowTearing: 1 allow tearing where supported, 0 never tear. Default 1."
               "\r\nAllowTearing=" +
               flag(graphics.allowTearing) +
               "\r\n; SwapChainBuffers: 2 or 3 back buffers. Default 2."
               "\r\nSwapChainBuffers=" +
               std::to_string(graphics.swapChainBuffers) +
               "\r\n; WaitableSwapChain: 0 off, 1 queue at most one frame and wait for the swap chain every frame."
               " Default 0."
               "\r\nWaitableSwapChain=" +
               flag(graphics.waitableSwapChain) +
               "\r\n; RenderRateOverrideHz: 0 off, or 10 to 5000 used in place of the display refresh rate by"
               " [Display] RenderRate. Default 0."
               "\r\nRenderRateOverrideHz=" +
               std::to_string(values.renderRateOverrideHz.value_or(0)) + "\r\n";
    }

    constexpr NameTable<RenderRateMode, 3> RenderRateNames{{
        {RenderRateMode::Display, "display"},
        {RenderRateMode::DisplayDouble, "double"},
        {RenderRateMode::Unlimited, "unlimited"},
    }};
    std::optional<std::string_view> RenderRateName(const RenderRateMode mode)
    {
        return NameIn(RenderRateNames, mode);
    }

    std::optional<RenderRateMode> ReadRenderRate(const std::string_view value)
    {
        return ValueIn(RenderRateNames, value);
    }

    bool IsSingleLine(const std::string_view value)
    {
        return value.size() <= 4096 && value.find_first_of("\r\n\0", 0, 3) ==
            std::string_view::npos;
    }

    template <class Integer> std::optional<Integer> ReadInteger(std::string_view value)
    {
        if (value.starts_with('+'))
            value.remove_prefix(1);
        Integer number{};
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
            return std::nullopt;
        return number;
    }

    // Sets target from an integer value; target keeps its value when it is not one.
    template <class Integer> [[nodiscard]] Problem ReadInto(Integer &target, const std::string_view value)
    {
        const auto number = ReadInteger<Integer>(value);
        if (!number)
            return InvalidInteger;
        target = *number;
        return std::nullopt;
    }

    // The top of music and effects before it became AudioVolumes::LevelMaximum.
    constexpr int FormerLevelMaximum = 300;

    // A music or effects volume. One a file saved when the top was FormerLevelMaximum (201..300%) is read as today's
    // top, so the player's "as loud as it goes" stays; any other value is read as it is and checked like the rest.
    // None when the text is not an integer.
    [[nodiscard]] std::optional<int> ReadLevelVolume(const std::string_view value)
    {
        const std::optional<int> number = ReadInteger<int>(value);
        const bool formerTop = number && *number > AudioVolumes::LevelMaximum && *number <= FormerLevelMaximum;
        return formerTop ? std::optional{AudioVolumes::LevelMaximum} : number;
    }

    // A missing, malformed or out-of-range pause entry keeps its default instead of failing the file.
    template <class Valid> void ReadPauseValue(int &target, const std::string_view value, Valid valid)
    {
        int number{};
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
            return;
        if (valid(number))
            target = number;
    }

    // [Diagnostics] switches fail the file when out of range, as DeviceRemovedData does: a mistyped experiment
    // should be noticed, not run as something else.
    [[nodiscard]] Problem ReadFlag(bool &target, const std::string_view value, const char *key)
    {
        const auto flag = ReadInteger<int>(value);
        if (!flag)
            return InvalidInteger;
        if (*flag != 0 && *flag != 1)
            return std::string(key) + " must be 0 or 1.";
        target = *flag == 1;
        return std::nullopt;
    }

    constexpr std::array GraphicsValidationLevels{GraphicsValidation::Off, GraphicsValidation::DebugLayer,
                                                  GraphicsValidation::GpuBased};

    [[nodiscard]] Problem ReadGraphicsValidation(GraphicsValidation &target, const std::string_view value)
    {
        const auto level = ReadInteger<int>(value);
        if (!level)
            return InvalidInteger;
        if (*level < 0 || *level >= static_cast<int>(GraphicsValidationLevels.size()))
            return "GraphicsValidation must be 0, 1 or 2.";
        target = GraphicsValidationLevels[static_cast<std::size_t>(*level)];
        return std::nullopt;
    }

    [[nodiscard]] bool SameAscii(const std::string_view left, const std::string_view right)
    {
        return std::ranges::equal(left, right, [](const char a, const char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        });
    }

    // Default, WARP (any case), an adapter number, or otherwise part of an adapter's name.
    [[nodiscard]] Problem ReadGraphicsAdapter(GraphicsDeviceDiagnosticsConfig &graphics, const std::string_view value)
    {
        if (value.empty() || SameAscii(value, "Default"))
            graphics.adapter = DefaultAdapter{};
        else if (SameAscii(value, "WARP"))
            graphics.adapter = WarpAdapter{};
        else if (std::ranges::all_of(value, [](const char c) { return c >= '0' && c <= '9'; }))
        {
            AdapterIndex adapter;
            if (auto problem = ReadInto(adapter.index, value))
                return problem;
            graphics.adapter = adapter;
        }
        else
            graphics.adapter = AdapterName{std::string(value)};
        return std::nullopt;
    }

    // What Save writes must read back as the same switches.
    [[nodiscard]] Problem ValidateGraphicsSwitches(const GraphicsDeviceDiagnosticsConfig &graphics)
    {
        if (static_cast<std::size_t>(graphics.validation) >= GraphicsValidationLevels.size())
            return "GraphicsValidation must be 0, 1 or 2.";
        if (graphics.swapChainBuffers != 2 && graphics.swapChainBuffers != 3)
            return "SwapChainBuffers must be 2 or 3.";
        const auto *named = std::get_if<AdapterName>(&graphics.adapter);
        if (named == nullptr)
            return std::nullopt;
        GraphicsDeviceDiagnosticsConfig readBack;
        if (auto problem = ReadGraphicsAdapter(readBack, named->part))
            return problem;
        const bool sameName = readBack.adapter == graphics.adapter;
        if (!sameName || !IsSingleLine(named->part))
            return "GraphicsAdapter must name part of an adapter on one line.";
        return std::nullopt;
    }

    // A key that is not one of the graphics switches is ignored.
    [[nodiscard]] Problem ReadGraphicsSwitch(GraphicsDeviceDiagnosticsConfig &graphics, const std::string_view key,
                                             const std::string_view value)
    {
        if (key == "GraphicsValidation")
            return ReadGraphicsValidation(graphics.validation, value);
        if (key == "GraphicsAdapter")
            return ReadGraphicsAdapter(graphics, value);
        if (key == "AllowTearing")
            return ReadFlag(graphics.allowTearing, value, "AllowTearing");
        if (key == "WaitableSwapChain")
            return ReadFlag(graphics.waitableSwapChain, value, "WaitableSwapChain");
        if (key != "SwapChainBuffers")
            return std::nullopt;
        const auto buffers = ReadInteger<std::uint32_t>(value);
        if (!buffers)
            return InvalidInteger;
        if (*buffers != 2 && *buffers != 3)
            return "SwapChainBuffers must be 2 or 3.";
        graphics.swapChainBuffers = *buffers;
        return std::nullopt;
    }

    bool IsIdentifierCharacter(char c)
    {
        const bool lower = c >= 'a' && c <= 'z';
        const bool upper = c >= 'A' && c <= 'Z';
        const bool letter = lower || upper;
        const bool digit = c >= '0' && c <= '9';
        const bool punctuation = c == '_' || c == '-' || c == '.';
        return letter || digit || punctuation;
    }

    bool IsIdentifier(std::string_view value)
    {
        return !value.empty() && value.size() <= 128 && std::ranges::all_of(value, IsIdentifierCharacter);
    }

    bool IsSupportedLanguage(const Language language)
    {
        return !LanguageCode(language).empty();
    }

    bool IsValidWindowExtent(const std::uint32_t extent)
    {
        return extent != 0 && extent <= 16384;
    }

    // Layouts that allow unassigned keys store those slots, the primary included, as 0.
    bool IsInvalidSavedKey(const std::uint16_t key, const bool allowUnassigned)
    {
        if (key == 0 && allowUnassigned)
            return false;
        return key < 8 || key > 254;
    }

    [[nodiscard]] bool UsesKey(const ModeInputLayout &layout, const std::uint16_t key)
    {
        return std::ranges::any_of(layout.bindings, [key](const ModeInputBinding &binding) {
            return std::ranges::find(binding.keys, key) != binding.keys.end();
        });
    }

    // "DspBufferLength must be 32, 64, 128, 256, 512 or 1024 samples.": the refusal of another length. A middleware
    // that opens the device's buffers takes the device's numbers: "... must be Default or 1 to 65536 samples.".
    [[nodiscard]] std::string BufferLengthRefusal(const AudioMiddlewareChoice &choice)
    {
        if (choice.deviceBuffers)
            return std::format("{} must be {} or 1 to {} samples.", choice.bufferKey, DeviceBufferName, MaxDeviceBufferLength);
        std::string list;
        for (std::size_t index = 0; index < DspBufferLengths.size(); ++index)
        {
            if (index > 0)
                list += index + 1 == DspBufferLengths.size() ? " or " : ", ";
            list += std::to_string(DspBufferLengths[index]);
        }
        return std::string(choice.bufferKey) + " must be " + list + " samples.";
    }

    [[nodiscard]] bool IsBufferLengthOf(const AudioMiddlewareChoice &choice, const std::uint32_t length)
    {
        if (length == PhantomCore::AudioOwnDspBufferLength)
            return choice.deviceBuffers;
        if (choice.deviceBuffers)
            return length <= MaxDeviceBufferLength;
        return std::ranges::find(DspBufferLengths, length) != DspBufferLengths.end();
    }

    // Names the file can spell and texts of one line; what a text means is its mode's business.
    [[nodiscard]] Problem ValidateModeSettings(const ModeSettings &settings)
    {
        for (const auto &[mode, entries] : settings)
        {
            if (!IsIdentifier(mode))
                return "Invalid mode identifier.";
            for (const auto &[name, text] : entries)
                if (!IsIdentifier(name) || !IsSingleLine(text))
                    return "Invalid mode option.";
        }
        return std::nullopt;
    }

    // Every check of one value or of a value with its own group; the restart key against the play keys is apart,
    // because a file may name a new restart key before the play keys that move out of its way.
    [[nodiscard]] Problem ValidateFields(const OptionValues &values)
    {
        if (!IsSupportedLanguage(values.language))
            return "Invalid language option.";
        const bool validDriver =
            DriverIndexOf(values.audioDriver).value_or(0) >= 0 && IsSingleLine(DriverNameOf(values.audioDriver));
        if (!validDriver)
            return "Invalid audio option.";
        const auto skin = utf8::ToUtf8(values.skinSet);
        if (!skin)
            return InvalidUnicode;
        const bool singleLineSkin = !skin->empty() && IsSingleLine(*skin);
        const bool dotSkin = values.skinSet == L"." || values.skinSet == L"..";
        if (!singleLineSkin || dotSkin || values.skinSet.find_first_of(L"/\\") != std::wstring::npos)
            return "The skin option must name one folder.";
        if (std::ranges::find(AudioMiddlewareChoices, values.audioMiddleware, &AudioMiddlewareChoice::value) ==
            AudioMiddlewareChoices.end())
            return "Invalid audio middleware option.";
        if (!values.volumes.IsValid())
            return std::format("MasterVolume must be 0..{} and MusicVolume and EffectsVolume 0..{}.",
                               AudioVolumes::MasterMaximum, AudioVolumes::LevelMaximum);
        for (const AudioMiddlewareChoice &choice : AudioMiddlewareChoices)
            if (!IsBufferLengthOf(choice, values.BufferLengthOf(choice.value)))
                return BufferLengthRefusal(choice);
        if (std::ranges::find(MusicLoadingChoices, values.musicLoading, &MusicLoadingChoice::value) == MusicLoadingChoices.end())
            return "MusicLoading must be whole or double.";
        const auto offers = [](const auto &choices, const auto value) {
            return std::ranges::any_of(choices, [value](const auto &choice) { return choice.value == value; });
        };
        if (!offers(DifficultyScaleChoices, values.difficultyScale) || !offers(DifficultyGoalChoices, values.difficultyGoal))
            return "Invalid difficulty option.";
        if (!IsScreenPercent(values.keyBeamOpacity))
            return "Key beam opacity must be a whole percentage within 0..100.";
        if (!IsScreenPercent(values.backgroundBrightness))
            return "Background brightness must be a whole percentage within 0..100.";
        if (!IsValidPauseResumeLeadInMs(values.pauseResumeLeadInMs))
            return "The Resume lead-in must be 0..3000 ms in 500 ms steps.";
        if (!IsValidPauseRewindMeasures(values.pauseRewindMeasures))
            return "The Rewind measure count must be 1..65535.";
        if (values.editor.splitHeight != FitEditorSplitHeight(values.editor.splitHeight))
            return std::format("The editor split height must be {}..{} in steps of {}.", MinEditorSplitHeight,
                               MaxEditorSplitHeight, EditorSplitHeightStep);
        if (auto problem = ValidateGraphicsSwitches(values.graphics))
            return problem;
        const auto overrideHz = values.renderRateOverrideHz;
        const bool overrideInRange =
            !overrideHz || (*overrideHz >= MinRenderRateOverrideHz && *overrideHz <= MaxRenderRateOverrideHz);
        if (!overrideInRange)
            return "RenderRateOverrideHz must be 0 or 10..5000.";
        if (!AudioOutputName(values.audioOutput))
            return "Invalid audio output option.";
        if (!RenderRateName(values.renderRate))
            return "Invalid render rate option.";
        if (!WindowModeName(values.windowMode))
            return "Invalid window mode option.";
        if (!IsValidWindowExtent(values.windowWidth) || !IsValidWindowExtent(values.windowHeight))
            return "Window dimensions must be within 1..16384 pixels.";
        const auto layouts = AvailableInputLayouts();
        for (const auto &[mode, bindings] : values.modeKeys)
        {
            if (!IsIdentifier(mode))
                return "Invalid mode identifier.";
            const auto layout = std::ranges::find(layouts, mode, &ModeInputLayout::modeId);
            const bool allowUnassigned = layout != layouts.end() && layout->allowUnassignedKeys;
            for (const auto &[id, keys] : bindings)
            {
                if (!IsIdentifier(id) || keys.empty() ||
                    std::ranges::any_of(keys, [allowUnassigned](const std::uint16_t key) {
                        return IsInvalidSavedKey(key, allowUnassigned);
                    }))
                    return "Invalid mode input keys.";
            }
        }
        return ValidateModeSettings(values.modeSettings);
    }

    // The mode's layout with the saved keys, or why the saved keys do not fit it.
    [[nodiscard]] std::variant<ModeInputLayout, std::string> ResolveSavedLayout(ModeInputLayout layout,
                                                                                const OptionValues &values)
    {
        const auto saved = values.modeKeys.find(layout.modeId);
        return ResolveInputLayout(std::move(layout),
                                  saved == values.modeKeys.end() ? InputKeyOverrides{} : saved->second);
    }

    // A key the player chooses for a game control pressed during play (the restart key, the skip key): no fixed game
    // control, no key the play screen uses itself (the local offset's -/+, the Debug freeze) and no play key of any
    // installed mode. name goes into the problem.
    [[nodiscard]] Problem ValidateGameControlKey(const OptionValues &values, const std::uint16_t key,
                                                 const std::string_view name)
    {
        if (IsReservedGameControlKey(key))
            return std::format("The {} key is reserved for another game control.", name);
        if (IsPlayScreenKey(key))
            return std::format("The {} key is used by the play screen (local offset or Debug freeze).", name);
        for (auto layout : AvailableInputLayouts())
        {
            const auto resolved = ResolveSavedLayout(std::move(layout), values);
            if (const auto *problem = std::get_if<std::string>(&resolved))
                return *problem;
            if (UsesKey(std::get<ModeInputLayout>(resolved), key))
                return std::format("The {} key cannot also be a play key.", name);
        }
        return std::nullopt;
    }

    [[nodiscard]] Problem ValidateRestartKey(const OptionValues &values)
    {
        return ValidateGameControlKey(values, values.restartKey, "restart");
    }

    // Space, the skip key's default, is a fixed game control that no play key can take; any other choice follows the
    // same rules as the restart key and differs from it.
    [[nodiscard]] Problem ValidateSkipKey(const OptionValues &values)
    {
        if (values.skipKey == DefaultSkipKey)
            return std::nullopt;
        if (values.skipKey == values.restartKey)
            return "The skip key cannot also be the restart key.";
        return ValidateGameControlKey(values, values.skipKey, "skip");
    }

    [[nodiscard]] Problem Validate(const OptionValues &values)
    {
        if (auto problem = ValidateFields(values))
            return problem;
        if (auto problem = ValidateRestartKey(values))
            return problem;
        return ValidateSkipKey(values);
    }

    // The restart key and the play keys are checked together after the whole file: a clash gives the restart key
    // its default first, then the play keys theirs.
    void RepairRestartKey(OptionValues &values, std::vector<std::string> &problems)
    {
        const auto problem = ValidateRestartKey(values);
        if (!problem)
            return;
        problems.push_back(std::string("Controls.RestartKey: ") + *problem);
        const auto defaults = DefaultValues();
        values.restartKey = defaults.restartKey;
        if (ValidateRestartKey(values))
            values.modeKeys = defaults.modeKeys;
    }

    // Checked after the restart key and the play keys are settled; a clash gives the skip key its default (Space).
    void RepairSkipKey(OptionValues &values, std::vector<std::string> &problems)
    {
        const auto problem = ValidateSkipKey(values);
        if (!problem)
            return;
        problems.push_back(std::string("Controls.SkipKey: ") + *problem);
        values.skipKey = DefaultValues().skipKey;
    }

    // Problems are joined on separate lines for the options panel and the log.
    [[nodiscard]] Problem JoinProblems(const std::vector<std::string> &problems)
    {
        if (problems.empty())
            return std::nullopt;
        std::string text;
        for (const auto &problem : problems)
            text += (text.empty() ? "" : "\n") + problem;
        return text;
    }

    // Sets target from UTF-8 text; target keeps its value when the text is not UTF-8.
    template <class Text> [[nodiscard]] Problem ReadText(Text &target, const std::string_view value)
    {
        auto text = utf8::ToWide(value);
        if (!text)
            return InvalidUtf8;
        target = Text(std::move(*text));
        return std::nullopt;
    }

    [[nodiscard]] Problem ReadGeneral(OptionValues &values, const std::string_view key, const std::string_view value)
    {
        if (key == "Language")
        {
            const auto language = LanguageOfCode(value);
            if (!language) return "Language must be ko, en or ja.";
            values.language = *language;
        }
        else if (key == "SkinSet") return ReadText(values.skinSet, value);
        else if (key == "GlobalOffsetMs")
            return ReadInto(values.globalOffsetMs, value);
        return std::nullopt;
    }

    // A folder the list refuses is left out, with the reason.
    [[nodiscard]] Problem ReadResult(const std::optional<SongFolderProblem> problem)
    {
        return problem ? std::optional{std::string(SongFolderProblemText(*problem))} : std::nullopt;
    }

    // SongsPath: the one folder of a file from before there were several.
    [[nodiscard]] Problem ReadSongsPath(SongFolders &folders, const SongFolderPlaces &places, const std::string_view value)
    {
        std::filesystem::path path;
        if (auto problem = ReadText(path, value))
            return problem;
        auto name = SongFolders::NameFor(path);
        return ReadResult(folders.Replace(0, {std::move(name), std::move(path)}, places));
    }

    constexpr std::string_view SongsSection = "Songs", SongFolderKey = "Folder", FirstSongFolderKey = "Folder1",
                               OsuFolderKey = "OsuFolder";
    constexpr char SongFolderSeparator = '|'; // No path holds it; a name may.

    [[nodiscard]] Problem ReadSongFolder(SongFolders &folders, const SongFolderPlaces &places, const bool first,
                                         const std::string_view value)
    {
        const auto separator = value.find(SongFolderSeparator);
        if (separator == std::string_view::npos)
            return "A Songs folder is <path>|<name>.";
        SongFolder folder;
        if (auto problem = ReadText(folder.path, value.substr(0, separator)))
            return problem;
        if (auto problem = ReadText(folder.name, value.substr(separator + 1)))
            return problem;
        // The first line starts the list anew, in place of SongsPath's folder.
        return ReadResult(first ? folders.Replace(0, std::move(folder), places) : folders.Add(std::move(folder), places));
    }

    // Folder1.., an OsuFolder for each that is osu!'s, then the folders chosen by name. A name no folder has chooses
    // the first for new songs and every folder to show, without a warning: its folder's line has already said why it is
    // not there.
    [[nodiscard]] Problem ReadSongs(SongFolders &folders, const SongFolderPlaces &places, const std::string_view key,
                                    const std::string_view value)
    {
        if (key.starts_with(SongFolderKey))
            return ReadSongFolder(folders, places, key == FirstSongFolderKey, value);
        std::wstring name;
        if (auto problem = ReadText(name, value))
            return problem;
        if (key == "ImportFolder")
            folders.SetImport(folders.Find(name).value_or(0));
        else if (const auto folder = folders.Find(name); key == OsuFolderKey && folder)
            folders.SetOsu(*folder, true, places);
        else if (key == "Shown")
            folders.Show(SongFolders::Screen::Gameplay, folders.Find(name));
        else if (key == "EditorShown")
            folders.Show(SongFolders::Screen::Editor, folders.Find(name));
        return std::nullopt;
    }

    [[nodiscard]] std::string SongsLines(const SongFolders &folders)
    {
        std::string lines = "\r\n\r\n[" + std::string(SongsSection) + "]";
        const auto &all = folders.All();
        for (std::size_t index = 0; index < all.size(); ++index)
            lines += std::format("\r\n{}{}={}{}{}", SongFolderKey, index + 1, utf8::ToUtf8(all[index].path.native()).value(),
                                 SongFolderSeparator, utf8::ToUtf8(all[index].name).value());
        const auto shown = [&](const SongFolders::Screen screen) {
            const auto index = folders.Shown(screen);
            return index ? utf8::ToUtf8(all[*index].name).value() : std::string{};
        };
        for (const auto &folder : all)
            if (folder.osu)
                lines += std::format("\r\n{}={}", OsuFolderKey, utf8::ToUtf8(folder.name).value());
        lines += "\r\nImportFolder=" + utf8::ToUtf8(folders.ImportFolder().name).value();
        return lines + "\r\nShown=" + shown(SongFolders::Screen::Gameplay) +
               "\r\nEditorShown=" + shown(SongFolders::Screen::Editor);
    }

    // Sets target from the name of one of `choices` (App/DifficultyDisplay.h); `refusal` says which there are.
    template <class Value, class Choices>
    [[nodiscard]] Problem ReadChoice(Value &target, const Choices &choices, const std::string_view name,
                                     const char *refusal)
    {
        const auto choice = std::ranges::find(choices, name, &Choices::value_type::name);
        if (choice == choices.end())
            return refusal;
        target = choice->value;
        return std::nullopt;
    }

    [[nodiscard]] Problem ReadDisplay(OptionValues &values, const std::string_view key, const std::string_view value)
    {
        if (key == "Width")
            return ReadInto(values.windowWidth, value);
        if (key == "Height")
            return ReadInto(values.windowHeight, value);
        if (key == "Notation")
        {
            if (value == "first") values.notation = TextNotation::First;
            else if (value == "romanized") values.notation = TextNotation::Romanized;
            else return "Notation must be first or romanized.";
        }
        else if (key == "DifficultyScale")
            return ReadChoice(values.difficultyScale, DifficultyScaleChoices, value, "DifficultyScale must be level or sr.");
        else if (key == "DifficultyGoal")
            return ReadChoice(values.difficultyGoal, DifficultyGoalChoices, value,
                              "DifficultyGoal must be perfect, fullcombo, 99, 96, 90 or 85.");
        else if (key == "KeyBeamOpacity")
            return ReadInto(values.keyBeamOpacity, value);
        else if (key == "BackgroundBrightness")
            return ReadInto(values.backgroundBrightness, value);
        else if (key == "RenderRate")
        {
            const auto rate = ReadRenderRate(value);
            if (!rate)
                return "RenderRate must be display, double or unlimited.";
            values.renderRate = *rate;
        }
        else if (key == "WindowMode")
        {
            const auto mode = ReadWindowMode(value);
            if (!mode)
                return "WindowMode must be windowed or borderless.";
            values.windowMode = *mode;
        }
        else if (key == "WindowX")
            return ReadInto(PositionOf(values).x, value);
        else if (key == "WindowY")
            return ReadInto(PositionOf(values).y, value);
        return std::nullopt;
    }

    // The parts between the commas, trimmed; an empty value has one empty part.
    [[nodiscard]] std::vector<std::string_view> CommaParts(std::string_view value)
    {
        std::vector<std::string_view> parts;
        for (;;)
        {
            const auto comma = value.find(',');
            parts.push_back(Trim(value.substr(0, comma)));
            if (comma == std::string_view::npos)
                return parts;
            value.remove_prefix(comma + 1);
        }
    }

    // The sections a mode has to itself are named by its id: [Keys.<mode>] and [Mode.<mode>].
    constexpr std::string_view KeysSectionPrefix = "Keys.", ModeSectionPrefix = "Mode.";

    // [Keys.<mode>] <binding>=<key>,<key>...
    [[nodiscard]] Problem ReadKeys(OptionValues &values, const std::string_view mode, const std::string_view key,
                                   const std::string_view value)
    {
        std::vector<std::uint16_t> keys;
        for (const std::string_view part : CommaParts(value))
        {
            const auto number = ReadInteger<std::uint16_t>(part);
            if (!number)
                return InvalidInteger;
            keys.push_back(*number);
        }
        values.modeKeys[std::string(mode)][std::string(key)] = std::move(keys);
        return std::nullopt;
    }

    // The rows named in the list; a name this build does not know is dropped.
    [[nodiscard]] EditorRowOrder ReadRowOrder(const std::string_view value)
    {
        std::vector<EditorEffectRow> rows;
        for (const std::string_view part : CommaParts(value))
        {
            const auto known = std::ranges::find(EditorEffectRowNames, part, &EditorEffectRowName::name);
            if (known != EditorEffectRowNames.end())
                rows.push_back(known->row);
        }
        return EditorRowOrder(rows);
    }

    // The list ReadRowOrder reads back.
    [[nodiscard]] std::string RowOrderSetting(const EditorRowOrder &order)
    {
        std::string names;
        for (const EditorEffectRow row : order.FromTop())
        {
            names += names.empty() ? "" : ",";
            names += std::ranges::find(EditorEffectRowNames, row, &EditorEffectRowName::row)->name;
        }
        return names;
    }

    // Nothing here fails the file: the arrangement is not worth a warning.
    void ReadEditor(EditorLayoutSettings &editor, const std::string_view key, const std::string_view value)
    {
        if (key == "SplitHeight")
            editor.splitHeight = FitEditorSplitHeight(ReadInteger<int>(value).value_or(DefaultEditorSplitHeight));
        else if (key == "RowOrder")
            editor.rowOrder = ReadRowOrder(value);
        else if (key == "PreviewLive")
            editor.previewLive = ReadInteger<int>(value).value_or(1) != 0;
    }

    [[nodiscard]] Problem ReadDiagnostics(OptionValues &values, const std::string_view key,
                                          const std::string_view value)
    {
        if (key == "DeviceRemovedData")
            return ReadFlag(values.deviceRemovedData, value, "DeviceRemovedData");
        if (key == "RenderRateOverrideHz")
        {
            // The file writes 0 for no override.
            std::uint32_t hz{};
            if (auto problem = ReadInto(hz, value))
                return problem;
            values.renderRateOverrideHz = hz == 0 ? std::nullopt : std::optional{hz};
            return std::nullopt;
        }
        return ReadGraphicsSwitch(values.graphics, key, value);
    }

    // What the file writes for no device number.
    constexpr int NoDriverIndex = -1; // style-allow(sentinel-default): Option.ini's own value; the settings keep an optional

    [[nodiscard]] Problem ReadAudio(OptionValues &values, const std::string_view key, const std::string_view value)
    {
        if (key == "Middleware")
        {
            const auto choice = std::ranges::find(AudioMiddlewareChoices, value, &AudioMiddlewareChoice::name);
            if (choice == AudioMiddlewareChoices.end())
                return "Middleware must be FMOD or PhantomAudio.";
            values.audioMiddleware = choice->value;
        }
        else if (key == "Output")
        {

            const auto output = ValueIn(SavedAudioOutputs, value);
            if (!output) return "Output must be Automatic, WASAPI, ASIO or WASAPIExclusive.";
            values.audioOutput = *output;
        }
        else if (key == "DriverIndex")
        {
            int index{};
            if (auto problem = ReadInto(index, value))
                return problem;
            if (index < NoDriverIndex)
                return "DriverIndex must be -1 or more.";
            values.audioDriver = MakeSavedAudioDriver(DriverNameOf(values.audioDriver),
                                                      index == NoDriverIndex ? std::nullopt : std::optional{index});
        }
        else if (key == "DriverName")
            values.audioDriver = MakeSavedAudioDriver(std::string(value), DriverIndexOf(values.audioDriver));
        else if (key == "MasterVolume") return ReadInto(values.volumes.master, value);
        else if (key == "MusicVolume" || key == "EffectsVolume")
        {
            const std::optional<int> level = ReadLevelVolume(value);
            if (!level)
                return InvalidInteger;
            (key == "MusicVolume" ? values.volumes.music : values.volumes.effects) = *level;
        }
        else if (const auto buffer = std::ranges::find(AudioMiddlewareChoices, key, &AudioMiddlewareChoice::bufferKey);
                 buffer != AudioMiddlewareChoices.end())
        {
            // The device's own buffer is a word; a middleware without one refuses it as it refuses a wrong number.
            std::uint32_t length = PhantomCore::AudioOwnDspBufferLength;
            const bool numbered = value != DeviceBufferName;
            if (numbered)
            {
                if (auto problem = ReadInto(length, value))
                    return problem;
            }
            // The device's own buffer is spelled by its word alone, not by the number that stands for it.
            const bool ownByNumber = numbered && length == PhantomCore::AudioOwnDspBufferLength;
            if (ownByNumber || !IsBufferLengthOf(*buffer, length))
                return BufferLengthRefusal(*buffer);
            values.SetBufferLengthOf(buffer->value, length);
        }
        else if (key == "StrictClockSync") return ReadFlag(values.strictClockSync, value, "StrictClockSync");
        else if (key == "MusicLoading")
        {
            const auto choice = std::ranges::find(MusicLoadingChoices, value, &MusicLoadingChoice::name);
            if (choice == MusicLoadingChoices.end())
                return "MusicLoading must be whole or double.";
            values.musicLoading = choice->value;
        }
        return std::nullopt;
    }

    // One key=value line of a section; a key no section knows is ignored.
    [[nodiscard]] Problem ReadValue(OptionValues &values, const std::string_view section,
                                    const std::string_view key, const std::string_view value)
    {
        if (section == "General")
            return ReadGeneral(values, key, value);
        if (section == "Display")
            return ReadDisplay(values, key, value);
        if (section == "Controls")
        {
            if (key == "SkipKey")
                return ReadInto(values.skipKey, value);
            return key == "RestartKey" ? ReadInto(values.restartKey, value) : std::nullopt;
        }
        if (section == "Pause")
        {
            if (key == "ResumeLeadInMs")
                ReadPauseValue(values.pauseResumeLeadInMs, value, IsValidPauseResumeLeadInMs);
            else if (key == "RewindMeasures")
                ReadPauseValue(values.pauseRewindMeasures, value, IsValidPauseRewindMeasures);
            return std::nullopt;
        }
        if (section == "Editor")
        {
            ReadEditor(values.editor, key, value);
            return std::nullopt;
        }
        if (section.starts_with(KeysSectionPrefix))
            return ReadKeys(values, section.substr(KeysSectionPrefix.size()), key, value);
        if (section.starts_with(ModeSectionPrefix))
        {
            values.modeSettings[std::string(section.substr(ModeSectionPrefix.size()))][std::string(key)] = value;
            return std::nullopt;
        }
        if (section == "Diagnostics")
            return ReadDiagnostics(values, key, value);
        if (section == "Audio")
            return ReadAudio(values, key, value);
        return std::nullopt;
    }

}

namespace
{
    [[nodiscard]] bool FlushToDisk(const std::filesystem::path &path) noexcept
    {
        const UniqueHandle handle(
            CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        return handle && FlushFileBuffers(handle.Get()) != FALSE;
    }
}

std::optional<std::string_view> AudioOutputName(const AudioOutputBackend output) noexcept
{
    return NameIn(SavedAudioOutputs, output);
}

std::string GraphicsAdapterSetting(const GraphicsDeviceDiagnosticsConfig &graphics)
{
    struct Setting
    {
        std::string operator()(const DefaultAdapter &) const { return "Default"; }
        std::string operator()(const WarpAdapter &) const { return "WARP"; }
        std::string operator()(const AdapterIndex &adapter) const { return std::to_string(adapter.index); }
        std::string operator()(const AdapterName &adapter) const { return adapter.part; }
    };
    return std::visit(Setting{}, graphics.adapter);
}

OptionSettings::OptionSettings(std::filesystem::path path, const BuiltInAssets &assets)
    : assets_(assets), path_(std::move(path)), values_(DefaultValues()), loadedMiddleware_(values_.audioMiddleware),
      loadedBufferLength_(values_.BufferLengthOf(loadedMiddleware_))
{
}

std::filesystem::path OptionSettings::SongsRoot() const
{
    return SongPlaces().Resolve(values_.songFolders.ImportFolder().path);
}

std::vector<std::filesystem::path> OptionSettings::SongsRoots() const
{
    const auto places = SongPlaces();
    std::vector<std::filesystem::path> roots;
    roots.reserve(values_.songFolders.All().size());
    for (const auto &folder : values_.songFolders.All())
        roots.push_back(places.Resolve(folder.path));
    return roots;
}

std::optional<std::filesystem::path> OptionSettings::ShownSongsRoot(const SongFolders::Screen screen) const
{
    const auto shown = values_.songFolders.Shown(screen);
    if (!shown)
        return std::nullopt;
    return SongPlaces().Resolve(values_.songFolders.All()[*shown].path);
}

SongFolderPlaces OptionSettings::SongPlaces() const
{
    return {assets_.UserSongsRoot(), assets_.ExecutableDirectory()};
}

std::filesystem::path OptionSettings::NextToExecutable(const BuiltInAssets &assets)
{
    return assets.ExecutableDirectory() / L"Option.ini";
}

std::string BufferLengthName(const std::uint32_t length)
{
    return length == PhantomCore::AudioOwnDspBufferLength ? std::string(DeviceBufferName) : std::to_string(length);
}

std::optional<std::string> OptionSettings::Load()
{
    auto warning = ReadFile();
    loadedMiddleware_ = values_.audioMiddleware;
    loadedBufferLength_ = values_.BufferLengthOf(loadedMiddleware_);
    return warning;
}

std::optional<std::string> OptionSettings::ReadFile()
{
    // Nothing of the file can be used: every value takes its default.
    const auto unusable = [this](std::string message) -> std::optional<std::string> {
        loadWarning_ = message;
        values_ = DefaultValues();
        ++revision_;
        KeepUnreadFile();
        return message;
    };
    auto candidate = DefaultValues();
    std::error_code unknown;
    const bool exists = std::filesystem::exists(path_, unknown);
    if (unknown)
        return unusable(FileSystemProblem(unknown, path_));
    if (!exists)
    {
        // The defaults are written at exit.
        values_ = std::move(candidate);
        loadWarning_.reset();
        unwritten_ = true;
        ++revision_;
        return std::nullopt;
    }
    std::ifstream file(path_, std::ios::binary);
    if (!file) return unusable("Unable to read Option.ini.");
    // A value that cannot be used keeps its default and the rest of the file still counts (risk report
    // item 11). The file as it was read is kept as Option.ini.bad before the next save replaces it.
    std::vector<std::string> problems;
    std::string section, line;
    bool firstLine = true;
    std::size_t lineNumber = 0;
    while (std::getline(file, line))
    {
        ++lineNumber;
        if (line.size() > 8192)
        {
            problems.push_back("line " + std::to_string(lineNumber) + " is too long");
            continue;
        }
        std::string_view text = line;
        if (firstLine && text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
        firstLine = false;
        text = Trim(text);
        if (text.empty() || text.front() == ';' || text.front() == '#') continue;
        if (text.front() == '[' && text.back() == ']')
        {
            section = Trim(text.substr(1, text.size() - 2));
            continue;
        }
        const auto separator = text.find('=');
        if (separator == std::string_view::npos)
        {
            problems.push_back("line " + std::to_string(lineNumber) + " is missing '='");
            continue;
        }
        const auto key = Trim(text.substr(0, separator));
        const OptionValues before = candidate;
        const auto value = Trim(text.substr(separator + 1));
        const bool songsPath = section == "General" && key == "SongsPath";
        auto problem = songsPath                 ? ReadSongsPath(candidate.songFolders, SongPlaces(), value)
                       : section == SongsSection ? ReadSongs(candidate.songFolders, SongPlaces(), key, value)
                                                 : ReadValue(candidate, section, key, value);
        if (!problem)
            problem = ValidateFields(candidate);
        if (problem)
        {
            candidate = before;
            problems.push_back(section + "." + std::string(key) + ": " + *problem);
        }
    }
    if (!file.eof())
        problems.push_back("the rest of the file could not be read");
    file.close();
    RepairRestartKey(candidate, problems);
    RepairSkipKey(candidate, problems);
    if (auto problem = Validate(candidate))
        return unusable(std::move(*problem));
    values_ = std::move(candidate);
    loadWarning_ = JoinProblems(problems);
    unwritten_ = false;
    ++revision_;
    if (loadWarning_)
        KeepUnreadFile();
    return loadWarning_;
}

// The next write rewrites Option.ini from the values in use, so a file with values that could not be used is copied
// to Option.ini.bad first: the user can still see or restore what was there. A failed copy only costs that copy.
void OptionSettings::KeepUnreadFile() const noexcept
{
    auto bad = path_;
    bad += L".bad";
    std::error_code ignored;
    if (std::filesystem::exists(path_, ignored))
        std::filesystem::copy_file(path_, bad, std::filesystem::copy_options::overwrite_existing, ignored);
}

namespace
{
    // "\r\nDspBufferLength=256\r\nPhantomAudioBufferLength=Default": every middleware's buffer under its own key.
    std::string AudioBufferLines(const OptionValues &values)
    {
        std::string lines;
        for (const AudioMiddlewareChoice &choice : AudioMiddlewareChoices)
            lines += "\r\n" + std::string(choice.bufferKey) + "=" + BufferLengthName(values.BufferLengthOf(choice.value));
        return lines;
    }

    // Option.ini's text for values (only values Validate passed: every name and text can be written). WriteFile writes
    // it; Save compares it to tell a volume-only change from the rest.
    std::string OptionText(const OptionValues &values)
    {
        std::ostringstream text;
        text << "[General]\r\nLanguage=" << LanguageCode(values.language)
             << "\r\nSkinSet=" << utf8::ToUtf8(values.skinSet).value() << "\r\nGlobalOffsetMs=" << values.globalOffsetMs
             << "\r\nSongsPath=" << utf8::ToUtf8(values.songFolders.ImportFolder().path.native()).value()
             << SongsLines(values.songFolders)
             << "\r\n\r\n[Display]\r\nWidth=" << values.windowWidth << "\r\nHeight=" << values.windowHeight
             << "\r\nWindowMode=" << WindowModeName(values.windowMode).value() << WindowPositionLines(values)
             << "\r\nNotation=" << (values.notation == TextNotation::Romanized ? "romanized" : "first")
             << "\r\nDifficultyScale=" << DifficultyChoiceOf(DifficultyScaleChoices, values.difficultyScale).name
             << "\r\nDifficultyGoal=" << DifficultyChoiceOf(DifficultyGoalChoices, values.difficultyGoal).name
             << "\r\nKeyBeamOpacity=" << values.keyBeamOpacity
             << "\r\nBackgroundBrightness=" << values.backgroundBrightness
             << "\r\nRenderRate=" << RenderRateName(values.renderRate).value()
             << "\r\n\r\n[Audio]\r\nMiddleware=" << ChoiceOf(values.audioMiddleware).name
             << "\r\nOutput=" << AudioOutputName(values.audioOutput).value() << "\r\nDriverIndex="
             << DriverIndexOf(values.audioDriver).value_or(NoDriverIndex)
             << "\r\nDriverName=" << DriverNameOf(values.audioDriver) << "\r\nMasterVolume=" << values.volumes.master
             << "\r\nMusicVolume=" << values.volumes.music << "\r\nEffectsVolume=" << values.volumes.effects
             << AudioBufferLines(values) << "\r\nStrictClockSync=" << (values.strictClockSync ? "1" : "0")
             << "\r\nMusicLoading="
             << std::ranges::find(MusicLoadingChoices, values.musicLoading, &MusicLoadingChoice::value)->name
             << "\r\n\r\n[Controls]\r\nRestartKey=" << values.restartKey << "\r\nSkipKey=" << values.skipKey
             << "\r\n\r\n[Pause]\r\nResumeLeadInMs=" << values.pauseResumeLeadInMs
             << "\r\nRewindMeasures=" << values.pauseRewindMeasures
             << "\r\n\r\n[Editor]\r\nSplitHeight=" << values.editor.splitHeight
             << "\r\nRowOrder=" << RowOrderSetting(values.editor.rowOrder)
             << "\r\nPreviewLive=" << (values.editor.previewLive ? 1 : 0) << DiagnosticsSection(values);
        for (const auto &[mode, entries] : values.modeSettings)
        {
            text << "\r\n[" << ModeSectionPrefix << mode << "]\r\n";
            for (const auto &[name, value] : entries)
                text << name << '=' << value << "\r\n";
        }
        for (const auto &[mode, bindings] : values.modeKeys)
        {
            text << "\r\n[" << KeysSectionPrefix << mode << "]\r\n";
            for (const auto &[id, keys] : bindings)
            {
                text << id << '=';
                for (std::size_t i = 0; i < keys.size(); ++i)
                    text << (i ? "," : "") << keys[i];
                text << "\r\n";
            }
        }
        return std::move(text).str();
    }
} // namespace

std::optional<std::string> OptionSettings::Save(const OptionValues &values)
{
    if (auto problem = Validate(values))
        return problem;
    // A change of the volumes alone counts in VolumeRevision only, so what shows the rest is not made again for
    // each Alt+wheel notch; any other change, a cleared load warning or a save of the same values counts in Revision.
    OptionValues sameVolumes = values;
    sameVolumes.volumes = values_.volumes;
    const bool volumesChanged = values.volumes != values_.volumes;
    const bool volumesOnly = volumesChanged && !loadWarning_ && OptionText(sameVolumes) == OptionText(values_);
    values_ = values;
    loadWarning_.reset();
    unwritten_ = true;
    if (volumesChanged)
        ++volumeRevision_;
    if (!volumesOnly)
        ++revision_;
    return std::nullopt;
}

std::optional<std::string> OptionSettings::WriteFile()
{
    if (!unwritten_)
        return std::nullopt;
    auto temporary = path_;
    temporary += L".tmp";
    // The values stay unwritten; a half-written temporary file goes.
    const auto failed = [&temporary](std::string message) -> std::optional<std::string> {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return message;
    };
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file << OptionText(values_);
    file.close();
    // The new contents reach the disk before the rename publishes them, so a power cut leaves the old file or
    // the new one, never an empty Option.ini.
    if (!file || !FlushToDisk(temporary) ||
        !MoveFileExW(temporary.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return failed("Unable to save Option.ini beside the executable.");
    unwritten_ = false;
    ++fileWrites_;
    return std::nullopt;
}

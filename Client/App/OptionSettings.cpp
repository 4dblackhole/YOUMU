#include "OptionSettings.h"
#include "YOUMUAssets.h"
#include "Mode/PlayGameModeFactory.h"
#include <algorithm>

#include <Windows.h>

#include <cctype>
#include <charconv>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

using namespace PhantomCore;

namespace
{
    OptionValues DefaultValues()
    {
        OptionValues values;
        switch (PRIMARYLANGID(GetUserDefaultUILanguage()))
        {
        case LANG_KOREAN: values.language = Language::Korean; break;
        case LANG_JAPANESE: values.language = Language::Japanese; break;
        default: values.language = Language::English; break;
        }
        return values;
    }
    std::string_view Trim(std::string_view value)
    {
        const auto begin = value.find_first_not_of(" \t\r\n");
        if (begin == std::string_view::npos) return {};
        const auto end = value.find_last_not_of(" \t\r\n");
        return value.substr(begin, end - begin + 1);
    }

    std::wstring DecodeUtf8(const std::string_view value)
    {
        if (value.empty()) return {};
        const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
            value.data(), static_cast<int>(value.size()), nullptr, 0);
        if (length <= 0) throw std::runtime_error("Option.ini contains invalid UTF-8.");
        std::wstring result(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
            static_cast<int>(value.size()), result.data(), length);
        return result;
    }

    std::string EncodeUtf8(const std::wstring &value)
    {
        if (value.empty()) return {};
        const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
            value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
        if (length <= 0) throw std::runtime_error("The option value is invalid Unicode.");
        std::string result(static_cast<std::size_t>(length), '\0');
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
            static_cast<int>(value.size()), result.data(), length, nullptr, nullptr);
        return result;
    }

    std::string_view OutputName(const AudioOutputBackend output)
    {

        switch (output)
        {
        case AudioOutputBackend::Automatic: return "Automatic";
        case AudioOutputBackend::Wasapi: return "WASAPI";
        case AudioOutputBackend::Asio: return "ASIO";
        default: throw std::runtime_error("Invalid audio output option.");
        }
    }

    std::string_view WindowModeName(const WindowMode mode)
    {
        switch (mode)
        {
        case WindowMode::Windowed: return "windowed";
        case WindowMode::Borderless: return "borderless";
        default: throw std::runtime_error("Invalid window mode option.");
        }
    }

    WindowMode ReadWindowMode(const std::string_view value)
    {
        for (const auto mode : {WindowMode::Windowed, WindowMode::Borderless})
            if (value == WindowModeName(mode))
                return mode;
        throw std::runtime_error("WindowMode must be windowed or borderless.");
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
               std::to_string(values.renderRateOverrideHz) + "\r\n";
    }

    std::string_view RenderRateName(const RenderRateMode mode)
    {
        switch (mode)
        {
        case RenderRateMode::Display: return "display";
        case RenderRateMode::DisplayDouble: return "double";
        case RenderRateMode::Unlimited: return "unlimited";
        default: throw std::runtime_error("Invalid render rate option.");
        }
    }

    RenderRateMode ReadRenderRate(const std::string_view value)
    {
        for (const auto mode : {RenderRateMode::Display, RenderRateMode::DisplayDouble, RenderRateMode::Unlimited})
            if (value == RenderRateName(mode))
                return mode;
        throw std::runtime_error("RenderRate must be display, double or unlimited.");
    }

    bool IsSingleLine(const std::string_view value)
    {
        return value.size() <= 4096 && value.find_first_of("\r\n\0", 0, 3) ==
            std::string_view::npos;
    }

    template <class Integer> Integer ReadInteger(std::string_view value)
    {
        if (value.starts_with('+'))
            value.remove_prefix(1);
        Integer number{};
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
            throw std::runtime_error("The option must be an integer within its valid range.");
        return number;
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
    [[nodiscard]] bool ReadFlag(const std::string_view value, const char *key)
    {
        const int flag = ReadInteger<int>(value);
        if (flag != 0 && flag != 1)
            throw std::runtime_error(std::string(key) + " must be 0 or 1.");
        return flag == 1;
    }

    constexpr std::array GraphicsValidationLevels{GraphicsValidation::Off, GraphicsValidation::DebugLayer,
                                                  GraphicsValidation::GpuBased};

    [[nodiscard]] GraphicsValidation ReadGraphicsValidation(const std::string_view value)
    {
        const int level = ReadInteger<int>(value);
        if (level < 0 || level >= static_cast<int>(GraphicsValidationLevels.size()))
            throw std::runtime_error("GraphicsValidation must be 0, 1 or 2.");
        return GraphicsValidationLevels[static_cast<std::size_t>(level)];
    }

    [[nodiscard]] bool SameAscii(const std::string_view left, const std::string_view right)
    {
        return std::ranges::equal(left, right, [](const char a, const char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        });
    }

    // Default, WARP (any case), an adapter number, or otherwise part of an adapter's name.
    void ReadGraphicsAdapter(GraphicsDeviceDiagnosticsConfig &graphics, const std::string_view value)
    {
        graphics.adapterIndex = 0;
        graphics.adapterName.clear();
        if (value.empty() || SameAscii(value, "Default"))
            graphics.adapter = GraphicsAdapterRequest::Default;
        else if (SameAscii(value, "WARP"))
            graphics.adapter = GraphicsAdapterRequest::Warp;
        else if (std::ranges::all_of(value, [](const char c) { return c >= '0' && c <= '9'; }))
        {
            graphics.adapter = GraphicsAdapterRequest::Index;
            graphics.adapterIndex = ReadInteger<std::uint32_t>(value);
        }
        else
        {
            graphics.adapter = GraphicsAdapterRequest::Name;
            graphics.adapterName = std::string(value);
        }
    }

    // What Save writes must read back as the same switches.
    void ValidateGraphicsSwitches(const GraphicsDeviceDiagnosticsConfig &graphics)
    {
        if (static_cast<std::size_t>(graphics.validation) >= GraphicsValidationLevels.size())
            throw std::runtime_error("GraphicsValidation must be 0, 1 or 2.");
        if (graphics.swapChainBuffers != 2 && graphics.swapChainBuffers != 3)
            throw std::runtime_error("SwapChainBuffers must be 2 or 3.");
        if (graphics.adapter != GraphicsAdapterRequest::Name)
            return;
        GraphicsDeviceDiagnosticsConfig readBack;
        ReadGraphicsAdapter(readBack, graphics.adapterName);
        const bool sameName = readBack.adapter == GraphicsAdapterRequest::Name && readBack.adapterName == graphics.adapterName;
        if (!sameName || !IsSingleLine(graphics.adapterName))
            throw std::runtime_error("GraphicsAdapter must name part of an adapter on one line.");
    }

    // Returns false for a key that is not one of the graphics switches.
    bool ReadGraphicsSwitch(GraphicsDeviceDiagnosticsConfig &graphics, const std::string_view key,
                            const std::string_view value)
    {
        if (key == "GraphicsValidation")
            graphics.validation = ReadGraphicsValidation(value);
        else if (key == "GraphicsAdapter")
            ReadGraphicsAdapter(graphics, value);
        else if (key == "AllowTearing")
            graphics.allowTearing = ReadFlag(value, "AllowTearing");
        else if (key == "WaitableSwapChain")
            graphics.waitableSwapChain = ReadFlag(value, "WaitableSwapChain");
        else if (key == "SwapChainBuffers")
        {
            const auto buffers = ReadInteger<std::uint32_t>(value);
            if (buffers != 2 && buffers != 3)
                throw std::runtime_error("SwapChainBuffers must be 2 or 3.");
            graphics.swapChainBuffers = buffers;
        }
        else
            return false;
        return true;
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
        switch (language)
        {
        case Language::Korean:
        case Language::English:
        case Language::Japanese:
            return true;
        default:
            return false;
        }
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

    // Every check of one value or of a value with its own group; the restart key against the play keys is apart,
    // because a file may name a new restart key before the play keys that move out of its way.
    void ValidateFields(const OptionValues &values)
    {
        if (!IsSupportedLanguage(values.language))
            throw std::runtime_error("Invalid language option.");
        const bool validMiddleware = IsSingleLine(values.audioMiddleware) && !values.audioMiddleware.empty();
        const bool validDriver = values.driverIndex >= -1 && IsSingleLine(values.driverName);
        if (!validMiddleware || !validDriver)
            throw std::runtime_error("Invalid audio option.");
        const auto skin = EncodeUtf8(values.skinSet);
        if (!IsSingleLine(EncodeUtf8(values.songsPath.wstring())))
            throw std::runtime_error("Songs path must fit a single UTF-8 INI line.");
        if (!values.songsPath.is_absolute() && values.songsPath.has_root_path())
            throw std::runtime_error("Songs path must be fully absolute or relative to the executable directory.");
        const bool singleLineSkin = !skin.empty() && IsSingleLine(skin);
        const bool dotSkin = values.skinSet == L"." || values.skinSet == L"..";
        if (!singleLineSkin || dotSkin || values.skinSet.find_first_of(L"/\\") != std::wstring::npos)
            throw std::runtime_error("The skin option must name one folder.");
        if (values.audioMiddleware != "FMOD")
            throw std::runtime_error("Only the FMOD audio middleware is installed.");
        if (!values.volumes.IsValid())
            throw std::runtime_error("Volumes must be whole percentages within 0..100.");
        if (std::ranges::find(DspBufferLengths, values.dspBufferLength) == DspBufferLengths.end())
            throw std::runtime_error("DspBufferLength must be 128, 256, 512 or 1024 samples.");
        if (!AudioVolumes::IsValidPercent(values.keyBeamOpacity))
            throw std::runtime_error("Key beam opacity must be a whole percentage within 0..100.");
        if (!AudioVolumes::IsValidPercent(values.backgroundBrightness))
            throw std::runtime_error("Background brightness must be a whole percentage within 0..100.");
        if (!IsValidPauseResumeLeadInMs(values.pauseResumeLeadInMs))
            throw std::runtime_error("The Resume lead-in must be 0..3000 ms in 500 ms steps.");
        if (!IsValidPauseRewindMeasures(values.pauseRewindMeasures))
            throw std::runtime_error("The Rewind measure count must be 1..65535.");
        ValidateGraphicsSwitches(values.graphics);
        const bool overrideInRange = values.renderRateOverrideHz >= MinRenderRateOverrideHz &&
                                     values.renderRateOverrideHz <= MaxRenderRateOverrideHz;
        if (values.renderRateOverrideHz != 0 && !overrideInRange)
            throw std::runtime_error("RenderRateOverrideHz must be 0 or 10..5000.");
        static_cast<void>(OutputName(values.audioOutput));
        static_cast<void>(RenderRateName(values.renderRate));
        static_cast<void>(WindowModeName(values.windowMode));
        if (!IsValidWindowExtent(values.windowWidth) || !IsValidWindowExtent(values.windowHeight))
            throw std::runtime_error("Window dimensions must be within 1..16384 pixels.");
        const auto layouts = AvailableInputLayouts();
        for (const auto &[mode, bindings] : values.modeKeys)
        {
            if (!IsIdentifier(mode))
                throw std::runtime_error("Invalid mode identifier.");
            const auto layout = std::ranges::find(layouts, mode, &ModeInputLayout::modeId);
            const bool allowUnassigned = layout != layouts.end() && layout->allowUnassignedKeys;
            for (const auto &[id, keys] : bindings)
            {
                if (!IsIdentifier(id) || keys.empty() ||
                    std::ranges::any_of(keys, [allowUnassigned](const std::uint16_t key) {
                        return IsInvalidSavedKey(key, allowUnassigned);
                    }))
                    throw std::runtime_error("Invalid mode input keys.");
            }
        }
    }

    void ValidateRestartKey(const OptionValues &values)
    {
        const auto layouts = AvailableInputLayouts();
        // The restart key is held during play, so no play key of any installed mode may share it.
        if (IsReservedGameControlKey(values.restartKey))
            throw std::runtime_error("The restart key is reserved for another game control.");
        for (auto layout : layouts)
        {
            const auto saved = values.modeKeys.find(layout.modeId);
            const auto resolved = ResolveInputLayout(
                std::move(layout), saved == values.modeKeys.end() ? InputKeyOverrides{} : saved->second);
            if (UsesKey(resolved, values.restartKey))
                throw std::runtime_error("The restart key cannot also be a play key.");
        }
    }

    void Validate(const OptionValues &values)
    {
        ValidateFields(values);
        ValidateRestartKey(values);
    }

    // The restart key and the play keys are checked together after the whole file: a clash gives the restart key
    // its default first, then the play keys theirs.
    void RepairRestartKey(OptionValues &values, std::vector<std::string> &problems)
    {
        try
        {
            ValidateRestartKey(values);
            return;
        }
        catch (const std::exception &error)
        {
            problems.push_back(std::string("Controls.RestartKey: ") + error.what());
        }
        const auto defaults = DefaultValues();
        values.restartKey = defaults.restartKey;
        try
        {
            ValidateRestartKey(values);
            return;
        }
        catch (const std::exception &)
        {
            values.modeKeys = defaults.modeKeys;
        }
    }

    // Problems are joined on separate lines for the options panel and the log.
    [[nodiscard]] std::string JoinProblems(const std::vector<std::string> &problems)
    {
        std::string text;
        for (const auto &problem : problems)
            text += (text.empty() ? "" : "\n") + problem;
        return text;
    }

    void ReadValue(OptionValues &values, const std::string_view section,
                   const std::string_view key, const std::string_view value)
    {
        if (section == "General")
        {
            if (key == "Language")
            {
                if (value == "ko") values.language = Language::Korean;
                else if (value == "en") values.language = Language::English;
                else if (value == "ja") values.language = Language::Japanese;
                else throw std::runtime_error("Language must be ko, en or ja.");
            }
            else if (key == "SkinSet") values.skinSet = DecodeUtf8(value);
            else if (key == "GlobalOffsetMs")
                values.globalOffsetMs = ReadInteger<std::int32_t>(value);
            else if (key == "SongsPath")
                values.songsPath = std::filesystem::path(DecodeUtf8(value));
        }
        else if (section == "Display")
        {
            if (key == "Width")
                values.windowWidth = ReadInteger<std::uint32_t>(value);
            else if (key == "Height")
                values.windowHeight = ReadInteger<std::uint32_t>(value);
            else if (key == "Notation")
            {
                if (value == "first") values.notation = TextNotation::First;
                else if (value == "romanized") values.notation = TextNotation::Romanized;
                else throw std::runtime_error("Notation must be first or romanized.");
            }
            else if (key == "KeyBeamOpacity")
                values.keyBeamOpacity = ReadInteger<int>(value);
            else if (key == "BackgroundBrightness")
                values.backgroundBrightness = ReadInteger<int>(value);
            else if (key == "RenderRate")
                values.renderRate = ReadRenderRate(value);
            else if (key == "WindowMode")
                values.windowMode = ReadWindowMode(value);
            else if (key == "WindowX")
                PositionOf(values).x = ReadInteger<std::int32_t>(value);
            else if (key == "WindowY")
                PositionOf(values).y = ReadInteger<std::int32_t>(value);
        }
        else if (section == "Controls")
        {
            if (key == "RestartKey")
                values.restartKey = ReadInteger<std::uint16_t>(value);
        }
        else if (section == "Pause")
        {
            if (key == "ResumeLeadInMs")
                ReadPauseValue(values.pauseResumeLeadInMs, value, IsValidPauseResumeLeadInMs);
            else if (key == "RewindMeasures")
                ReadPauseValue(values.pauseRewindMeasures, value, IsValidPauseRewindMeasures);
        }
        else if (section.starts_with("Keys."))
        {
            std::vector<std::uint16_t> keys;
            auto remaining = value;
            for (;;)
            {
                const auto comma = remaining.find(',');
                keys.push_back(ReadInteger<std::uint16_t>(Trim(remaining.substr(0, comma))));
                if (comma == std::string_view::npos)
                    break;
                remaining.remove_prefix(comma + 1);
            }
            values.modeKeys[std::string(section.substr(5))][std::string(key)] = std::move(keys);
        }
        else if (section == "Diagnostics")
        {
            if (key == "DeviceRemovedData")
                values.deviceRemovedData = ReadFlag(value, "DeviceRemovedData");
            else if (key == "RenderRateOverrideHz")
                values.renderRateOverrideHz = ReadInteger<std::uint32_t>(value);
            else
                static_cast<void>(ReadGraphicsSwitch(values.graphics, key, value));
        }
        else if (section == "Audio")
        {
            if (key == "Middleware") values.audioMiddleware = value;
            else if (key == "Output")
            {

                if (value == "Automatic") values.audioOutput = AudioOutputBackend::Automatic;
                else if (value == "WASAPI") values.audioOutput = AudioOutputBackend::Wasapi;
                else if (value == "ASIO") values.audioOutput = AudioOutputBackend::Asio;
                else throw std::runtime_error("Output must be Automatic, WASAPI or ASIO.");
            }
            else if (key == "DriverIndex")
            {
                const auto result = std::from_chars(value.data(), value.data() + value.size(),
                                                    values.driverIndex);
                if (result.ec != std::errc{} || result.ptr != value.data() + value.size())
                    throw std::runtime_error("DriverIndex must be an integer.");
            }
            else if (key == "DriverName") values.driverName = value;
            else if (key == "MasterVolume") values.volumes.master = ReadInteger<int>(value);
            else if (key == "MusicVolume") values.volumes.music = ReadInteger<int>(value);
            else if (key == "EffectsVolume") values.volumes.effects = ReadInteger<int>(value);
            else if (key == "DspBufferLength") values.dspBufferLength = ReadInteger<std::uint32_t>(value);
        }
    }

}

namespace
{
    // Closes a file handle when its scope ends.
    struct HandleCloser
    {
        void operator()(const HANDLE handle) const noexcept
        {
            CloseHandle(handle);
        }
    };
    using UniqueHandle = std::unique_ptr<void, HandleCloser>;

    [[nodiscard]] bool FlushToDisk(const std::filesystem::path &path) noexcept
    {
        const HANDLE opened = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                          FILE_ATTRIBUTE_NORMAL, nullptr);
        if (opened == INVALID_HANDLE_VALUE)
            return false;
        const UniqueHandle handle(opened);
        return FlushFileBuffers(handle.get()) != FALSE;
    }
}

std::string GraphicsAdapterSetting(const GraphicsDeviceDiagnosticsConfig &graphics)
{
    if (graphics.adapter == GraphicsAdapterRequest::Warp)
        return "WARP";
    if (graphics.adapter == GraphicsAdapterRequest::Index)
        return std::to_string(graphics.adapterIndex);
    if (graphics.adapter == GraphicsAdapterRequest::Name)
        return graphics.adapterName;
    return "Default";
}

OptionSettings::OptionSettings(std::filesystem::path path) : path_(std::move(path)), values_(DefaultValues()) {}

std::filesystem::path OptionSettings::SongsRoot() const
{
    if (values_.songsPath.empty())
        return UserSongsRoot();
    return (values_.songsPath.is_absolute() ? values_.songsPath
                                            : AssetExecutableDirectory() / values_.songsPath)
        .lexically_normal();
}

std::filesystem::path OptionSettings::NextToExecutable()
{
    return AssetExecutableDirectory() / L"Option.ini";
}

bool OptionSettings::Load(std::string &error)
{
    error.clear();
    try
    {
        auto candidate = DefaultValues();
        if (!std::filesystem::exists(path_))
        {
            if (!Save(candidate, error))
                throw std::runtime_error(error);
            return true;
        }
        std::ifstream file(path_, std::ios::binary);
        if (!file) throw std::runtime_error("Unable to read Option.ini.");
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
            try
            {
                ReadValue(candidate, section, key, Trim(text.substr(separator + 1)));
                ValidateFields(candidate);
            }
            catch (const std::exception &invalid)
            {
                candidate = before;
                problems.push_back(section + "." + std::string(key) + ": " + invalid.what());
            }
        }
        if (!file.eof())
            problems.push_back("the rest of the file could not be read");
        file.close();
        RepairRestartKey(candidate, problems);
        Validate(candidate);
        values_ = std::move(candidate);
        loadWarning_ = JoinProblems(problems);
        ++revision_;
        if (problems.empty())
            return true;
        KeepUnreadFile();
        error = loadWarning_;
        return false;
    }
    catch (const std::exception &exception)
    {
        error = exception.what();
        loadWarning_ = error;
        values_ = DefaultValues();
        ++revision_;
        KeepUnreadFile();
        return false;
    }
}

// The next save rewrites Option.ini from the values in use, so a file with values that could not be used is copied
// to Option.ini.bad first: the user can still see or restore what was there. A failed copy only costs that copy.
void OptionSettings::KeepUnreadFile() const noexcept
{
    try
    {
        auto bad = path_;
        bad += L".bad";
        std::error_code ignored;
        if (std::filesystem::exists(path_, ignored))
            std::filesystem::copy_file(path_, bad, std::filesystem::copy_options::overwrite_existing, ignored);
    }
    catch (const std::exception &)
    {
    }
}

bool OptionSettings::Save(const OptionValues &values, std::string &error)
{
    error.clear();
    auto temporary = path_;
    temporary += L".tmp";
    try
    {
        Validate(values);
        // Allocate the publication candidate before replacing the persisted file.
        OptionValues candidate = values;
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        const auto language = values.language == Language::Korean ? "ko" : values.language == Language::Japanese ? "ja" : "en";
        file << "[General]\r\nLanguage=" << language
             << "\r\nSkinSet=" << EncodeUtf8(values.skinSet) << "\r\nGlobalOffsetMs=" << values.globalOffsetMs
             << "\r\nSongsPath=" << EncodeUtf8(values.songsPath.wstring())
             << "\r\n\r\n[Display]\r\nWidth=" << values.windowWidth << "\r\nHeight=" << values.windowHeight
             << "\r\nWindowMode=" << WindowModeName(values.windowMode) << WindowPositionLines(values)
             << "\r\nNotation=" << (values.notation == TextNotation::Romanized ? "romanized" : "first")
             << "\r\nKeyBeamOpacity=" << values.keyBeamOpacity
             << "\r\nBackgroundBrightness=" << values.backgroundBrightness
             << "\r\nRenderRate=" << RenderRateName(values.renderRate)
             << "\r\n\r\n[Audio]\r\nMiddleware=" << values.audioMiddleware
             << "\r\nOutput=" << OutputName(values.audioOutput) << "\r\nDriverIndex=" << values.driverIndex
             << "\r\nDriverName=" << values.driverName << "\r\nMasterVolume=" << values.volumes.master
             << "\r\nMusicVolume=" << values.volumes.music << "\r\nEffectsVolume=" << values.volumes.effects
             << "\r\nDspBufferLength=" << values.dspBufferLength
             << "\r\n\r\n[Controls]\r\nRestartKey=" << values.restartKey
             << "\r\n\r\n[Pause]\r\nResumeLeadInMs=" << values.pauseResumeLeadInMs
             << "\r\nRewindMeasures=" << values.pauseRewindMeasures << DiagnosticsSection(values);
        for (const auto &[mode, bindings] : values.modeKeys)
        {
            file << "\r\n[Keys." << mode << "]\r\n";
            for (const auto &[id, keys] : bindings)
            {
                file << id << '=';
                for (std::size_t i = 0; i < keys.size(); ++i)
                    file << (i ? "," : "") << keys[i];
                file << "\r\n";
            }
        }
        file.close();
        // The new contents reach the disk before the rename publishes them, so a power cut leaves the old file or
        // the new one, never an empty Option.ini.
        if (!file || !FlushToDisk(temporary) ||
            !MoveFileExW(temporary.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Unable to save Option.ini beside the executable.");
        values_ = std::move(candidate);
        loadWarning_.clear();
        ++revision_;
        return true;
    }
    catch (const std::exception &exception)
    {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        error = exception.what();
        return false;
    }
}

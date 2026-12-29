#pragma once

#include "App/AudioMiddleware.h"
#include "App/AudioVolumes.h"
#include "App/ControlKeys.h"
#include "App/DifficultyDisplay.h"
#include "App/EditorLayoutSettings.h"
#include "App/MusicLoading.h"
#include "App/SavedAudioDriver.h"
#include "App/SongFolders.h"
#include "Model/Submodules/NotationText.h"
#include "PhantomCore.h"
#include "Texts/TextCatalog.h"

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// [Diagnostics] RenderRateOverrideHz accepts 0 or a rate in this range.
inline constexpr std::uint32_t MinRenderRateOverrideHz = 10;
inline constexpr std::uint32_t MaxRenderRateOverrideHz = 5000;
// Screen percentages (key beam opacity, background brightness) are 0..MaxScreenPercent.
inline constexpr int MaxScreenPercent = 100;
[[nodiscard]] constexpr bool IsScreenPercent(const int percent) noexcept
{
    return percent >= 0 && percent <= MaxScreenPercent;
}

// Mixer buffer lengths offered in the options, in samples (four buffers each). They are what the game asks for: an
// output that has no such length opens the nearest it has and the engine's record tells which.
inline constexpr std::array<std::uint32_t, 6> DspBufferLengths{32, 64, 128, 256, 512, 1024};
// The longest length Option.ini takes for a middleware that opens the device's buffers. Its list holds the device's
// own numbers too (the least it opens, the length that plays), which are no lengths of the list above: every length up
// to this one is read, and no device's period is as long.
inline constexpr std::uint32_t MaxDeviceBufferLength = 65536;
// Option.ini's word for the device's own buffer (PhantomCore::AudioOwnDspBufferLength), and a length as the file and
// the log spell it: that word or the number of samples.
inline constexpr std::string_view DeviceBufferName = "Default";
[[nodiscard]] std::string BufferLengthName(std::uint32_t length);

// The pause menu starts from these until it saves a choice; GameplayPauseChoice uses the same defaults.
inline constexpr int DefaultPauseResumeLeadInMs = 500;
inline constexpr int MaxPauseResumeLeadInMs = 3000;
inline constexpr int PauseResumeLeadInStepMs = 500;
inline constexpr int DefaultPauseRewindMeasures = 4;
inline constexpr int MaxPauseRewindMeasures = 65535;
[[nodiscard]] constexpr bool IsValidPauseResumeLeadInMs(const int milliseconds) noexcept
{
    if (milliseconds < 0 || milliseconds > MaxPauseResumeLeadInMs)
        return false;
    return milliseconds % PauseResumeLeadInStepMs == 0;
}
[[nodiscard]] constexpr bool IsValidPauseRewindMeasures(const int measures) noexcept
{
    return measures >= 1 && measures <= MaxPauseRewindMeasures;
}

// [Mode.<mode id>] <name>=<text>: what each game mode keeps for itself, by mode id, as the file spells it.
using ModeSettings = std::map<std::string, std::map<std::string, std::string, std::less<>>, std::less<>>;

struct OptionValues
{
    Language language{Language::Korean};
    std::wstring skinSet{L"Default Skin"};
    // [Audio] Middleware. The engine starts on it, so a change applies from the next start.
    AudioMiddleware audioMiddleware{DefaultAudioMiddleware};
    PhantomCore::AudioOutputBackend audioOutput{PhantomCore::AudioOutputBackend::Automatic};
    SavedAudioDriver audioDriver;
    AudioVolumes volumes;
    // [Audio] the mixer buffer length of each middleware under its own key (AudioMiddlewareChoice::bufferKey): one of
    // DspBufferLengths, or, where the middleware opens the device's buffers, the device's own or a length up to
    // MaxDeviceBufferLength. The engine reads the one of its middleware when it starts.
    AudioBufferLengthSet bufferLengths{FirstAudioBufferLengths()};
    [[nodiscard]] std::uint32_t BufferLengthOf(const AudioMiddleware middleware) const noexcept
    {
        return bufferLengths[static_cast<std::size_t>(middleware)];
    }
    void SetBufferLengthOf(const AudioMiddleware middleware, const std::uint32_t length) noexcept
    {
        bufferLengths[static_cast<std::size_t>(middleware)] = length;
    }
    // [Audio] StrictClockSync. The audio system moves the sound back to its time whenever a device's clock carried
    // it half a millisecond away (AudioSystem::SetClockCorrection); the game sets it at start and when it is chosen.
    // A middleware that cannot do it leaves it as it is saved.
    bool strictClockSync{};
    // [Audio] MusicLoading. A play, a preview or an editor reads it when it loads its music.
    MusicLoading musicLoading{MusicLoading::WholeFile};
    std::uint32_t windowWidth{1280}, windowHeight{720};
    // Framed window, or an unframed picture centred on a black monitor-sized backdrop.
    PhantomCore::WindowMode windowMode{PhantomCore::WindowMode::Windowed};
    // Top-left of the game picture from the top-left of its monitor; empty keeps the mode's default placement.
    std::optional<PhantomCore::WindowPosition> windowPosition;
    // Song, artist, chart and maker texts: the first notation, or the romanized line.
    TextNotation notation{TextNotation::First};
    // [Display] what every shown chart difficulty is: its number and the goal it is for.
    DifficultyScale difficultyScale{DifficultyScale::Level};
    DifficultyGoal difficultyGoal{DifficultyGoal::Accuracy96};
    // Key beam opacity for every mode, 0..100%; 100 draws the beam as it always was.
    int keyBeamOpacity{100};
    // Play-screen background brightness, 0 (black) .. 100 (the image as it is); osu!'s background dim.
    int backgroundBrightness{100};
    // How often the engine renders: the display refresh rate, twice that rate, or after every update.
    PhantomCore::RenderRateMode renderRate{PhantomCore::RenderRateMode::DisplayDouble};
    std::int32_t globalOffsetMs{};
    // [General] SongsPath (the folder new songs go to, for builds that know only one) and [Songs]: Folder1.. as
    // <path>|<name>, OsuFolder (one line for each), ImportFolder, Shown and EditorShown by name. A file without [Songs]
    // has the one folder of SongsPath.
    SongFolders songFolders;
    std::uint16_t restartKey{DefaultRestartKey}; // [Controls] RestartKey; a missing entry keeps the default.
    std::uint16_t skipKey{DefaultSkipKey}; // [Controls] SkipKey, the same way. It has no control in the options panel.
    // [Pause] The pause menu's last Resume lead-in (0..3000 ms in 500 ms steps) and Rewind measure count.
    // A missing or out-of-range entry reads as the default without failing the rest of the file.
    int pauseResumeLeadInMs{DefaultPauseResumeLeadInMs};
    int pauseRewindMeasures{DefaultPauseRewindMeasures};
    // [Editor] The chart editor's arrangement. An entry that cannot be used is made usable without a warning: a height
    // becomes the nearest usable one, an unknown row is dropped and a missing row follows in the default order, and
    // PreviewLive is on unless it reads 0.
    EditorLayoutSettings editor;
    // [Diagnostics] DeviceRemovedData, 0 or 1. On, the graphics backend remembers which operation the GPU
    // finished last (D3D12 DRED), which costs a little on every draw; it is for chasing a lost device. The
    // engine reads it when it starts. It has no control in the options panel.
    bool deviceRemovedData{};
    // [Diagnostics] graphics switches for crash experiments: GraphicsValidation (0 off, 1 debug layer, 2 also
    // GPU-based), GraphicsAdapter (Default, WARP, an adapter number or part of its name), AllowTearing (0/1),
    // SwapChainBuffers (2/3) and WaitableSwapChain (0/1). The defaults are the engine's normal behaviour. Read at
    // start only, no control in the options panel, and ignored by a build made without them (GraphicsSwitches.h).
    PhantomCore::GraphicsDeviceDiagnosticsConfig graphics;
    // [Diagnostics] RenderRateOverrideHz, MinRenderRateOverrideHz..MaxRenderRateOverrideHz: the engine's base render
    // rate in place of the display refresh rate (RenderRate display draws at it, double at twice it, unlimited
    // ignores it); empty for none, which the file writes as 0. A crash experiment switch like the ones above.
    std::optional<std::uint32_t> renderRateOverrideHz;
    std::map<std::string, std::map<std::string, std::vector<std::uint16_t>>> modeKeys;
    // [Mode.<mode id>] The options a game mode has of its own. Only the mode's own code names and reads its entries
    // (App/TaikoSettings.h), and takes one it cannot use as missing: the file keeps any text, so an entry here never
    // costs another option.
    ModeSettings modeSettings;
};

// Option.ini's names for the audio outputs it can save; NoSound is never saved.
inline constexpr std::array<std::pair<PhantomCore::AudioOutputBackend, std::string_view>, 4> SavedAudioOutputs{{
    {PhantomCore::AudioOutputBackend::Automatic, "Automatic"},
    {PhantomCore::AudioOutputBackend::Wasapi, "WASAPI"},
    {PhantomCore::AudioOutputBackend::Asio, "ASIO"},
    {PhantomCore::AudioOutputBackend::WasapiExclusive, "WASAPIExclusive"},
}};
// The output's name in Option.ini; empty for an output it cannot save (NoSound).
[[nodiscard]] std::optional<std::string_view> AudioOutputName(PhantomCore::AudioOutputBackend output) noexcept;

// The GraphicsAdapter value as Option.ini writes it: "Default", "WARP", the adapter number, or the name part.
[[nodiscard]] std::string GraphicsAdapterSetting(const PhantomCore::GraphicsDeviceDiagnosticsConfig &graphics);

class BuiltInAssets;

// Owns the persistent values, independently of the panel and audio handles. A change is checked and published in
// memory at once (Save); the file is written once, by WriteFile, which the game calls as it shuts down (user
// decision: every option reaches Option.ini at exit). A crash or a killed process loses the changes of that run.
class OptionSettings final
{
  public:
    // Borrows assets for the executable folder (relative Songs paths) and the default Songs folder. Their owner
    // (wWinMain in the game, the test itself in tests) is declared before this object's owner and outlives it.
    OptionSettings(std::filesystem::path path, const BuiltInAssets &assets);
    // <game>/Option.ini.
    [[nodiscard]] static std::filesystem::path NextToExecutable(const BuiltInAssets &assets);
    [[nodiscard]] const std::filesystem::path &Path() const noexcept { return path_; }
    [[nodiscard]] const OptionValues &Values() const noexcept { return values_; }
    // The middleware the last Load took and its mixer buffer length: what the game started with. The engine reads
    // both only at start, so the middleware runs, and on one that cannot change its buffer while it plays this length
    // is the one in use, whatever was saved since.
    [[nodiscard]] AudioMiddleware LoadedMiddleware() const noexcept { return loadedMiddleware_; }
    [[nodiscard]] std::uint32_t LoadedBufferLength() const noexcept { return loadedBufferLength_; }
    // The folder new songs go to.
    [[nodiscard]] std::filesystem::path SongsRoot() const;
    // Every Songs folder in the player's order.
    [[nodiscard]] std::vector<std::filesystem::path> SongsRoots() const;
    // The folder `screen` shows; none shows them all.
    [[nodiscard]] std::optional<std::filesystem::path> ShownSongsRoot(SongFolders::Screen screen) const;
    [[nodiscard]] SongFolderPlaces SongPlaces() const;
    // Counts up when something but the volumes changes (Load, and every Save that is not of the volumes alone).
    // VolumeRevision counts up when the volumes change: Alt+wheel and the volume sliders, so the options drawer
    // refreshes its volume rows only, not the whole drawer.
    [[nodiscard]] std::uint64_t Revision() const noexcept { return revision_; }
    [[nodiscard]] std::uint64_t VolumeRevision() const noexcept { return volumeRevision_; }
    // What the last Load could not use, until the next Save; none when all was used.
    [[nodiscard]] const std::optional<std::string> &LoadWarning() const noexcept { return loadWarning_; }
    // A value that cannot be used keeps its default (a missing or unreadable file: every value) and the warning is
    // returned; the file as read is copied to Option.ini.bad, since the next write rewrites it. Nothing: all was used.
    // A missing file is written with the defaults by the next WriteFile.
    [[nodiscard]] std::optional<std::string> Load();
    // Takes the values in memory: why they were refused (the ones in use stay), or nothing. The file is not touched.
    [[nodiscard]] std::optional<std::string> Save(const OptionValues &values);
    // Writes the values in use to the file (an atomic replacement) when something changed since the last Load or
    // write; nothing to write is no failure. Why the file was not written (the values stay unwritten), or nothing.
    [[nodiscard]] std::optional<std::string> WriteFile();
    // Whether values were taken since the last Load or write.
    [[nodiscard]] bool HasUnwrittenChanges() const noexcept { return unwritten_; }
    // How many times the file was written so far (tests count the writes).
    [[nodiscard]] std::uint64_t FileWrites() const noexcept { return fileWrites_; }

  private:
    [[nodiscard]] std::optional<std::string> ReadFile();
    void KeepUnreadFile() const noexcept;

    const BuiltInAssets &assets_;
    std::filesystem::path path_;
    OptionValues values_;
    AudioMiddleware loadedMiddleware_;
    std::uint32_t loadedBufferLength_;
    std::optional<std::string> loadWarning_;
    std::uint64_t revision_{}, volumeRevision_{};
    bool unwritten_{};
    std::uint64_t fileWrites_{};

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

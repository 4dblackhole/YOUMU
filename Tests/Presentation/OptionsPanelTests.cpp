#include "App/OptionSettings.h"
#include "App/TaikoSettings.h"
#include "DifficultyRules.h"
#include "GameFlow/AudioDeviceHold.h"
#include "AudioResults.h"
#include "GameScene/RhythmTestScene/Submodules/GameplayPauseAction.h"
#include "Mode/PlayGameModeFactory.h"
#include "OptionsTestPoints.h"
#include "Presentation/ModePresentation.h"
#include "Presentation/OptionsPanel.h"
#include "Presentation/OptionsPanel/Submodules/OptionsSongFolders.h"
#include "Presentation/SceneWheel.h"
#include "Presentation/UiAlert.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiKit.h"
#include "Presentation/UiNameDialog.h"
#include "Presentation/VolumeOverlay.h"
#include "TestAssets.h"
#include "TestAudioBackends.h"
#include "Utility/SharedFile.h"
#include "YOUMUAssets.h"

#include <tuple>
#include <vector>
#include <memory>
#include <optional>
#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <set>
#include <array>
#include <limits>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>
#include "../TestFailureReporting.h"

using namespace PhantomCore;

namespace PhantomCore
{
struct InputStateTestAccess
{
    static void Wheel(InputState &input, float delta) { input.Reset(); input.AddMouseWheel(delta, 1); }
    static void Key(InputState &input, std::uint16_t key) { input.Reset(); input.SetKey(key, true, 1); }
    static void Move(InputState &input) { input.Reset(); input.AddMouseDelta(1, 0, 1); }
    static void Press(InputState &input) { input.Reset(); input.SetMouseButton(MouseButton::Left, true, 1); }
    static void Release(InputState &input) { input.BeginUpdate(); input.SetMouseButton(MouseButton::Left, false, 2); }
    // The next frame with the button still held: no new press edge.
    static void Hold(InputState &input) { input.BeginUpdate(); }
    static void AltWheel(InputState &input, float delta)
    {
        input.Reset();
        input.SetKey(VK_LMENU, true, 1);
        input.AddMouseWheel(delta, 1);
    }
};
} // namespace PhantomCore


namespace
{
    // Takes a file away for a test and puts it back, with its bytes, at the end.
    class KeptFile final
    {
      public:
        explicit KeptFile(std::filesystem::path file) : file_(std::move(file)), bytes_(ReadWholeFile(file_))
        {
            std::error_code ignored;
            std::filesystem::remove(file_, ignored);
        }
        KeptFile(const KeptFile &) = delete;
        KeptFile &operator=(const KeptFile &) = delete;
        ~KeptFile()
        {
            std::error_code ignored;
            std::filesystem::remove(file_, ignored);
            if (bytes_)
                static_cast<void>(ReplaceWholeFile(file_, {*bytes_}));
        }

      private:
        std::filesystem::path file_;
        std::optional<std::string> bytes_;
    };


    void Check(bool condition, const char *message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    // Registry entries are data that the options panel, gameplay audio and the
    // editor read without mode-specific branches, so they must match the domain
    // layouts they describe.
    void TestModePresentationRegistry()
    {
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        const auto layouts = AvailableInputLayouts();
        std::set<std::string_view> modeIds;
        for (const auto *presentation : ModePresentations())
        {
            if (presentation == nullptr)
                throw std::runtime_error("Registered presentation entries are never null.");
            Check(modeIds.insert(presentation->modeId).second, "Each mode has one presentation entry.");
            Check(FindModePresentation(presentation->modeId) == presentation, "Lookup returns the registered entry.");
            const auto layout = std::ranges::find(layouts, presentation->modeId, &ModeInputLayout::modeId);
            Check(layout != layouts.end(), "A presentation entry must describe a registered play mode.");
            for (const auto &caption : presentation->bindingCaptions)
                Check(std::ranges::find(layout->bindings, caption.id, &ModeInputBinding::id) != layout->bindings.end() &&
                          !texts.Get(Language::English, caption.textKey).empty(),
                      "Binding captions must name a layout binding and an existing text key.");
            std::set<std::string_view> soundIds;
            for (const auto &sound : presentation->hitSounds)
            {
                Check(!sound.soundIds.empty() && sound.skinSound.starts_with(std::string(presentation->modeId) + "."),
                      "Hit sound entries need a skin key of their mode and at least one sound id.");
                for (const char *id : sound.soundIds)
                    Check(id && *id && soundIds.insert(id).second, "A sound id is registered by one file only.");
            }
            if (const auto *overlay = presentation->keyOverlay)
            {
                Check(overlay->faces.size() == layout->bindings.size(), "A key overlay has one face per binding.");
                const bool positiveFaces = std::ranges::all_of(overlay->faces, [](const ModeKeyOverlayFace &face) {
                    return face.sourceBounds.width > 0 && face.sourceBounds.height > 0;
                });
                Check(!overlay->nodePrefix.empty() && positiveFaces &&
                          !texts.Get(Language::English, overlay->titleTextKey).empty(),
                      "A key overlay needs node names, a title text and sized key faces.");
            }
        }
        Check(FindModePresentation("Unknown") == nullptr && FindModePresentation("") == nullptr,
              "Unregistered modes use the default inline key rows without built-in hit sounds.");
    }

    // The colours each mode's grey note art is tinted with, as the gameplay lane shows them.
    void TestModeNoteColors()
    {
        constexpr Color red{0.95F, 0.25F, 0.29F, 1.0F}, blue{0.18F, 0.58F, 0.95F, 1.0F};
        constexpr Color purple{0.65F, 0.25F, 0.90F, 1.0F}, gold{1.0F, 0.64F, 0.12F, 1.0F}, white{1, 1, 1, 1};
        const auto same = [](const Color left, const Color right) {
            return std::array{left.red, left.green, left.blue, left.alpha} ==
                   std::array{right.red, right.green, right.blue, right.alpha};
        };
        using enum NoteVisualKind;
        const std::array expected{std::pair{Unknown, red},  std::pair{Don, red},         std::pair{Kat, blue},
                                  std::pair{BigDon, red},   std::pair{BigKat, blue},     std::pair{Purple, purple},
                                  std::pair{Roll, gold},    std::pair{BigRoll, gold},    std::pair{Balloon, red},
                                  std::pair{DengDeng, gold}, std::pair{DonBuzz, red},    std::pair{KatBuzz, blue}};
        for (const auto &[kind, color] : expected)
        {
            Check(same(NoteColor("Taiko", kind), color), "Every Taiko note kind keeps its colour.");
            Check(same(NoteColor("Unknown", kind), white), "A mode without an entry shows its note art untinted.");
        }
    }

    class TestBackend final : public TestAudioBackend
    {
      public:
        // Whether WASAPI Exclusive is refused, and its devices when they are others than the shared output's.
        bool rejectExclusive{};
        std::vector<AudioDeviceInfo> aloneDevices;
        AudioOutputBackend requested{AudioOutputBackend::Automatic};
        int driver{};
        int lastSetDriver{-1};
        bool usedDefault{};
        // The device's own length and the lengths it takes, and the latency the output reports.
        AudioBufferLengths lengths{};
        std::uint32_t buffer{BufferLength}, latencyFrames{};
        std::optional<std::string> bufferRefusal;
        // The length asked for last. With `lengthsOf` set (the lengths of the output that plays on a device), the
        // lengths and the buffer follow the output, the device and the hold, as a device's do: the length asked for
        // stays, and each device opens what it has for it.
        std::uint32_t asked{AudioOwnDspBufferLength};
        std::function<AudioBufferLengths(AudioOutputBackend, int)> lengthsOf;
        // What a device opens for a length asked of it (AudioBufferLengths).
        [[nodiscard]] static std::uint32_t Opened(const AudioBufferLengths &device, const std::uint32_t length) noexcept
        {
            if (length == AudioOwnDspBufferLength || length > device.most)
                return device.own;
            if (length <= device.least)
                return device.least;
            const std::uint32_t past = (length - device.least) % device.step;
            return past == 0 ? length : length + device.step - past;
        }
        void Reopen()
        {
            if (!lengthsOf)
                return;
            lengths = lengthsOf(ActiveOutput(), driver);
            buffer = Opened(lengths, asked);
            latencyFrames = buffer * 3;
        }
        // Strict clock sync: whether the backend can correct its clock, whether it does, and a refusal to change it.
        bool supportsCorrection{}, corrects{};
        std::optional<std::string> correctionRefusal;
        std::vector<AudioDeviceInfo> devices;
        void SetDevices()
        {
            if (requested == AudioOutputBackend::WasapiExclusive && !aloneDevices.empty())
                devices = aloneDevices;
            else devices = {{AudioOutputBackend::Wasapi, 0, "Speakers", 48000, 2},
                            {AudioOutputBackend::Wasapi, 2, "Headphones", 48000, 2}};
            driver = devices.front().driverIndex;
        }
        std::optional<std::string> Initialize(const AudioConfig &config) override
        {
            requested = config.preferredBackend;
            SetDevices();
            return std::nullopt;
        }
        AudioOutputBackend RequestedOutput() const noexcept override { return requested; }
        // WASAPI Exclusive: whether the device can be held alone, and whether the program holds it. Shared plays in its
        // place while it is not held.
        bool cannotHold{}, held{true};
        AudioOutputBackend ActiveOutput() const noexcept override
        {
            const bool alone = requested == AudioOutputBackend::WasapiExclusive && held && !cannotHold;
            if (requested == AudioOutputBackend::WasapiExclusive && !alone)
                return AudioOutputBackend::Wasapi;
            return requested == AudioOutputBackend::Automatic ? AudioOutputBackend::Wasapi : requested;
        }
        // How often the hold was changed, and a reason to refuse the next changes with.
        int holdChanges{};
        std::optional<std::string> holdRefusal;
        bool ExclusiveOutputHeld() const noexcept override { return held; }
        std::optional<std::string> SetExclusiveOutputHeld(const bool value) override
        {
            ++holdChanges;
            if (holdRefusal)
                return holdRefusal;
            held = value;
            Reopen();
            return std::nullopt;
        }
        std::optional<std::string> SetOutputBackend(AudioOutputBackend value) override
        {
            if (value == AudioOutputBackend::WasapiExclusive && rejectExclusive)
                return "WASAPI Exclusive unavailable";
            if (value != requested) { requested = value; SetDevices(); }
            Reopen();
            return std::nullopt;
        }
        int DriverCount() const noexcept override { return 6; }
        const std::vector<AudioDeviceInfo> &OutputDrivers() const noexcept override { return devices; }
        std::optional<int> ActiveDriverIndex() const noexcept override { return driver; }
        std::optional<std::string> SetOutputDriver(int index) override
        {
            for (const auto &entry : devices)
            {
                if (entry.driverIndex != index) continue;
                lastSetDriver = driver = index;
                Reopen();
                return std::nullopt;
            }
            return "Missing device";
        }
        std::optional<std::string> UseDefaultOutputDriver() override
        {
            usedDefault = true;
            driver = devices.front().driverIndex;
            Reopen();
            return std::nullopt;
        }
        std::optional<int> RequestedSampleRate() const noexcept override { return std::nullopt; }
        AudioBufferLengths DspBufferLengths() const noexcept override { return lengths; }
        bool KeepsSoundsThroughBufferChange() const noexcept override { return true; }
        std::uint32_t DspBufferLength() const noexcept override { return buffer; }
        std::optional<std::string> SetDspBufferSize(const std::uint32_t length, int) override
        {
            if (bufferRefusal)
                return bufferRefusal;
            asked = length;
            buffer = Opened(lengths, length);
            // As the library does: what the device keeps ahead and one block.
            latencyFrames = buffer * 3;
            return std::nullopt;
        }
        std::uint32_t OutputLatencyFrames() const noexcept override { return latencyFrames; }
        bool SupportsClockCorrection() const noexcept override { return supportsCorrection; }
        bool ClockCorrection() const noexcept override { return corrects; }
        std::optional<std::string> SetClockCorrection(const bool value) override
        {
            if (correctionRefusal)
                return correctionRefusal;
            corrects = value;
            return std::nullopt;
        }
    };
    TestBackend *backend{};
    int backendCreations{};
    std::unique_ptr<IAudioBackend> CreateBackend()
    {
        auto value = std::make_unique<TestBackend>();
        backend = value.get();
        ++backendCreations;
        return value;
    }
    std::variant<std::unique_ptr<IAudioClipBackend>, std::string> CreateClip(IAudioBackend &,
                                                                             const std::filesystem::path &,
                                                                             AudioLoadMode)
    {
        return std::make_unique<TestAudioClip>();
    }

    Visual2DNode &FindNode(Visual2DNode &root, std::string_view name)
    {
        if (root.Name() == name) return root;
        for (const auto &child : root.Children())
        {
            try { return FindNode(*child, name); }
            catch (const std::out_of_range &) {}
        }
        throw std::out_of_range("Node not found");
    }
    bool SameColor(const Color a, const Color b)
    {
        return std::abs(a.red - b.red) + std::abs(a.green - b.green) + std::abs(a.blue - b.blue) +
                   std::abs(a.alpha - b.alpha) < .001F;
    }
    // The node and every ancestor are visible (a closed engine dialog hides its layer entry).
    bool ShownNode(const Visual2DNode &node)
    {
        for (const Visual2DNode *at = &node; at != nullptr; at = at->Parent())
            if (!at->IsVisible()) return false;
        return true;
    }
    DropdownComponent &Combo(Visual2DCanvas &canvas, std::string_view name)
    {
        return ui_kit::DropdownOf(FindNode(canvas.Root(), name));
    }
    Action Select(Visual2DCanvas &canvas, std::string_view name, std::size_t index)
    {
        Action action;
        action.change = Action::SelectionChanged{index};
        action.source = FindNode(canvas.Root(), name).Id();
        return action;
    }
    // A rail click scrolls the continuous body to that section.
    Point Centre(const Visual2DNode &node)
    {
        const auto bounds = node.BoundsInCanvas();
        return {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
    }
    // One Update as a Scene holding the drawer runs it: the pointer router, the keyboard router (the focus follows
    // the press, then the typed events), then the drawer answers the actions they raised.
    void Drive(OptionsPanel &panel, Visual2DCanvas &canvas, Visual2DInputRouter &router, Visual2DKeyboardRouter &keyboard,
               const Point at, const bool down, const bool changed, const std::span<const TextInputEvent> typed = {})
    {
        PointerInput pointer;
        pointer.position = at;
        pointer.leftButtonDown = down;
        pointer.leftButtonPressed = down && changed;
        pointer.leftButtonReleased = !down && changed;
        // The drawer moves its content (a section jump) without the pointer; the Scene then refreshes the hit test.
        router.InvalidateHitTest();
        router.Process(canvas, pointer);
        const KeyboardCanvas entry{&canvas, &router, {}};
        static_cast<void>(keyboard.Process({&entry, 1}, {typed, nullptr}));
        for (const Action &action : canvas.TakeActions())
            static_cast<void>(panel.ProcessAction(action));
        canvas.Update(0);
    }
    // Scrolls the drawer's body until node is inside it, as a wheel turn would; the pointer reaches only what shows.
    void Reveal(Visual2DCanvas &canvas, Visual2DNode &node)
    {
        options_test::Reveal(canvas, FindNode(canvas.Root(), "Options.Viewport"), node);
    }
    using options_test::CountNodes, options_test::SliderPoint;
    std::wstring SliderText(Visual2DNode &slider)
    {
        return std::wstring(FindNode(slider, "Slider.Value").GetComponent<TextVisualComponent>()->Text());
    }
    void Section(OptionsPanel &panel, Visual2DCanvas &canvas, std::string_view name)
    {
        Action action;
        action.change = Action::Clicked{};
        action.source = FindNode(canvas.Root(), std::string("Options.Rail.") + std::string(name)).Id();
        Check(panel.ProcessAction(action), "An options rail click must be consumed.");
    }
    bool Lit(Visual2DCanvas &canvas, std::string_view name)
    {
        return FindNode(FindNode(canvas.Root(), std::string("Options.Rail.") + std::string(name)), "Marker").IsVisible();
    }
    float Top(Visual2DNode &node)
    {
        const auto bounds = node.BoundsInCanvas();
        return bounds.y + bounds.height;
    }
    std::wstring TextOf(Visual2DNode &node)
    {
        return std::wstring(node.GetComponent<TextVisualComponent>()->Text());
    }

    void TestPanelAppearanceAndClosing(OptionsPanel &panel, Visual2DCanvas &canvas,
                                       Visual2DInputRouter &router)
    {
        const auto luminance = [](Color c) { return .2126F * c.red + .7152F * c.green + .0722F * c.blue; };
        const auto background =
            FindNode(canvas.Root(), "Options.Panel").GetComponent<SpriteVisualComponent>()->Style().normal;
        const auto rail = FindNode(canvas.Root(), "Options.Rail").GetComponent<SpriteVisualComponent>()->Style().normal;
        Check(background.alpha == 1 && rail.alpha == 1 && luminance(rail) + .5F < luminance(background),
              "The opaque drawer is edged by its navy category rail.");
        const auto field = FindNode(canvas.Root(), "Options.Output.Combo").BoundsInCanvas();
        const auto line = FindNode(canvas.Root(), "Options.Output.Line").BoundsInCanvas();
        Check(line.height == 2 && line.y == field.y && line.width == field.width,
              "Fields carry the redesign's two-pixel underline.");
        const auto drawer = FindNode(canvas.Root(), "Options.Panel").BoundsInCanvas();
        Check(drawer.width == 432 && drawer.height == 720 &&
                  FindNode(canvas.Root(), "Options.Rail").BoundsInCanvas().width == 64,
              "The drawer is 432 wide with a 64px rail.");
        const auto b = FindNode(canvas.Root(), "Options.Output.Combo").BoundsInCanvas();
        PointerInput pointer;
        pointer.position = {b.x + b.width / 2, b.y + b.height / 2};
        pointer.leftButtonDown = pointer.leftButtonPressed = true;
        router.Process(canvas, pointer);
        pointer.leftButtonDown = pointer.leftButtonPressed = false;
        pointer.leftButtonReleased = true;
        router.Process(canvas, pointer);
        static_cast<void>(canvas.TakeActions());
        Check(Combo(canvas, "Options.Output.Combo").IsOpen(), "The close test must begin with a visible popup.");
        Check(panel.HandleKey(VK_ESCAPE, router) && !Combo(canvas, "Options.Output.Combo").IsOpen(),
              "ESC must consume the command and collapse popups without requiring a pointer inside the panel.");
        Check(!panel.ProcessAction(Select(canvas, "Options.Language.Combo", 1)),
              "Pending selections must be ignored during panel closing.");
        panel.Update(.05);
        Check(panel.IsVisible() && !panel.IsOpen() && !panel.HandleKey(VK_ESCAPE, router),
              "While it slides out the drawer already leaves ESC to its host.");
        panel.Update(.2);
        Check(!panel.IsVisible() && !panel.HandleKey(VK_ESCAPE, router),
              "A closed panel must release ESC to its host.");
        panel.Toggle(); // Opening and immediately closing also consumes the command.
        Check(panel.HandleKey(VK_ESCAPE, router), "ESC at zero animation progress must still be consumed.");
        panel.Update(.2);
        Check(!panel.IsVisible(), "Closing at zero progress must not reopen the panel.");
        panel.Toggle();
        panel.Update(.2);
        Check(panel.IsVisible() && !Combo(canvas, "Options.Output.Combo").IsOpen(),
              "Reopening must begin with collapsed fields.");
    }

    // [Pause] keeps the pause menu's last Resume lead-in and Rewind count. A missing or out-of-range entry
    // reads as the default and leaves the rest of the file as it was.
    void TestPauseChoiceEntries(const std::filesystem::path &path)
    {
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings(path, assets);
        { std::ofstream file(path); file << "[General]\nLanguage=en\n"; }
        Check(!settings.Load() && settings.Values().pauseResumeLeadInMs == DefaultPauseResumeLeadInMs &&
                  settings.Values().pauseRewindMeasures == DefaultPauseRewindMeasures,
              "An Option.ini without [Pause] starts the menu at 0.5 seconds and the default measure count.");
        const GameplayPauseChoice menuDefaults;
        Check(menuDefaults.leadIn.count() == std::int64_t{DefaultPauseResumeLeadInMs} * 1'000 &&
                  menuDefaults.measures == static_cast<std::size_t>(DefaultPauseRewindMeasures),
              "The saved defaults match the pause menu's own defaults.");
        auto values = settings.Values();
        values.pauseResumeLeadInMs = 0;
        values.pauseRewindMeasures = 12;
        values.globalOffsetMs = -7;
        Check(!settings.Save(values) && !settings.WriteFile(), "Pause values must save.");
        OptionSettings reloaded(path, assets);
        Check(!reloaded.Load() && reloaded.Values().pauseResumeLeadInMs == 0 &&
                  reloaded.Values().pauseRewindMeasures == 12,
              "A saved zero-second Resume and 12-measure Rewind read back.");
        Check(reloaded.Values().language == Language::English && reloaded.Values().globalOffsetMs == -7,
              "Saving the pause values keeps every other option.");
        for (const std::string entries :
             {"ResumeLeadInMs=3500\nRewindMeasures=0\n", "ResumeLeadInMs=700\nRewindMeasures=70000\n",
              "ResumeLeadInMs=-500\nRewindMeasures=-1\n", "ResumeLeadInMs=abc\nRewindMeasures=\n"})
        {
            { std::ofstream file(path); file << "[General]\nLanguage=en\nGlobalOffsetMs=-7\n\n[Pause]\n" << entries; }
            Check(!settings.Load() && !settings.LoadWarning(),
                  "An out-of-range pause entry must not fail the rest of Option.ini.");
            Check(settings.Values().pauseResumeLeadInMs == DefaultPauseResumeLeadInMs &&
                      settings.Values().pauseRewindMeasures == DefaultPauseRewindMeasures,
                  "An out-of-range pause entry reads as its default.");
            Check(settings.Values().language == Language::English && settings.Values().globalOffsetMs == -7,
                  "An out-of-range pause entry keeps the other entries.");
        }
        { std::ofstream file(path); file << "[Pause]\nResumeLeadInMs=3000\nRewindMeasures=65535\n"; }
        Check(!settings.Load() && settings.Values().pauseResumeLeadInMs == 3000 &&
                  settings.Values().pauseRewindMeasures == 65535,
              "The largest pause values read as they are.");
        values = settings.Values();
        values.pauseResumeLeadInMs = 250;
        Check(settings.Save(values).has_value(), "Saving a Resume lead-in between half-second steps is refused.");
    }

    // The module's ways of playing of one tool, as indices of DifficultyRules::Styles() in its order.
    std::vector<std::size_t> StylesOf(const DifficultyTool tool)
    {
        std::vector<std::size_t> indices;
        const auto styles = DifficultyRules::Styles();
        for (std::size_t style = 0; style < styles.size(); ++style)
            if (styles[style].tool == tool)
                indices.push_back(style);
        return indices;
    }

    // [Mode.<mode id>] keeps what a game mode has of its own. The Taiko mode's entries name the tool and the way of
    // playing chart difficulties are shown for; whatever they hold, the rest of the file is read without a warning.
    void TestModeEntries(const std::filesystem::path &path)
    {
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings(path, assets);
        const auto styles = DifficultyRules::Styles();
        const auto written = [&path] {
            std::ifstream file(path, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(file), {});
        };
        { std::ofstream file(path); file << "[General]\nLanguage=en\n"; }
        Check(!settings.Load() && TaikoDifficultyBasis(settings.Values()) == DifficultyBasis{},
              "An Option.ini without [Mode.Taiko] shows the keyboard's easiest difficulty.");

        // Each tool with nothing chosen, and each of its ways of playing, reads back.
        std::size_t kept = 0;
        for (const auto &tool : DifficultyToolChoices)
        {
            std::vector<std::optional<std::size_t>> choices{std::nullopt};
            for (const std::size_t style : StylesOf(tool.value))
                choices.emplace_back(style);
            Check(choices.size() > 1, "Every tool has ways of playing.");
            for (const auto &style : choices)
            {
                const DifficultyBasis basis{tool.value, style};
                auto values = settings.Values();
                SetTaikoDifficultyBasis(values, basis);
                values.globalOffsetMs = -7;
                Check(!settings.Save(values) && !settings.WriteFile(), "A difficulty basis must save.");
                OptionSettings reloaded(path, assets);
                Check(!reloaded.Load() && TaikoDifficultyBasis(reloaded.Values()) == basis,
                      "A saved tool and way of playing read back.");
                Check(reloaded.Values().language == Language::English && reloaded.Values().globalOffsetMs == -7,
                      "Saving the difficulty basis keeps every other option.");
                const auto name = style ? std::string(styles[*style].name) : std::string("Easiest");
                Check(written().find("[Mode.Taiko]\r\nDifficultyStyle=" + name + "\r\nDifficultyTool=" + std::string(tool.name) + "\r\n") !=
                          std::string::npos,
                      "The file names the way of playing as the measuring module does, not by its number.");
                ++kept;
            }
        }
        Check(kept == styles.size() + DifficultyToolCount, "Every way of playing was saved once.");

        // What cannot be used reads as the easiest way of the tool, and costs no other entry.
        const std::string keyboardStyle(styles[StylesOf(DifficultyTool::Keyboard).back()].name);
        const std::string drumStyle(styles[StylesOf(DifficultyTool::Drum).front()].name);
        struct Unusable
        {
            std::string entries;
            DifficultyBasis read;
        };
        const std::vector<Unusable> unusable{
            {"DifficultyTool=keyboard\nDifficultyStyle=없는타법\n", {}},
            {"DifficultyTool=drum\nDifficultyStyle=없는타법\n", {DifficultyTool::Drum, std::nullopt}},
            {"DifficultyTool=drum\nDifficultyStyle=" + keyboardStyle + "\n", {DifficultyTool::Drum, std::nullopt}},
            {"DifficultyTool=keyboard\nDifficultyStyle=" + drumStyle + "\n", {}},
            {"DifficultyTool=piano\nDifficultyStyle=" + drumStyle + "\n", {}},
            {"DifficultyTool=Drum\nDifficultyStyle=" + drumStyle + "\n", {}},
            {"DifficultyStyle=3\n", {}},
            {"DifficultyStyle=\nDifficultyTool=\n", {}},
            {"DifficultyStyle=Easiest\n", {}},
            {"DifficultyTool=drum\n", {DifficultyTool::Drum, std::nullopt}},
            {"", {}},
        };
        for (const auto &[entries, read] : unusable)
        {
            { std::ofstream file(path); file << "[General]\nLanguage=en\nGlobalOffsetMs=-7\n\n[Mode.Taiko]\n" << entries << "\n[Pause]\nRewindMeasures=12\n"; }
            Check(!settings.Load() && !settings.LoadWarning(), "A way of playing that cannot be used must not fail Option.ini.");
            Check(TaikoDifficultyBasis(settings.Values()) == read, "It reads as the easiest way of its tool.");
            Check(settings.Values().language == Language::English && settings.Values().globalOffsetMs == -7 &&
                      settings.Values().pauseRewindMeasures == 12,
                  "It keeps the entries before and after it.");
        }

        // A name this build does not know stays as it was written until the option is chosen again; another mode's
        // section and an entry nobody reads stay too.
        { std::ofstream file(path); file << "[Mode.Piano]\nLanes=7\n[Mode.Taiko]\nDifficultyStyle=내일의타법\nOther=a b = c\n"; }
        Check(!settings.Load() && !settings.LoadWarning(), "Unknown mode entries are read.");
        auto values = settings.Values();
        values.globalOffsetMs = 3;
        Check(!settings.Save(values) && !settings.WriteFile(), "Another option saves beside them.");
        OptionSettings later(path, assets);
        Check(!later.Load() && !later.LoadWarning() && later.Values().globalOffsetMs == 3, "The rewritten file reads back.");
        const auto &rewritten = later.Values().modeSettings;
        Check(rewritten.at("Piano").at("Lanes") == "7" && rewritten.at("Taiko").at("Other") == "a b = c",
              "A rewrite keeps another mode's section and an entry nobody reads.");
        Check(rewritten.at("Taiko").at("DifficultyStyle") == "내일의타법", "And a way of playing this build does not know.");
        values = later.Values();
        SetTaikoDifficultyBasis(values, {DifficultyTool::Drum, std::nullopt});
        Check(!later.Save(values) && later.Values().modeSettings.at("Taiko").at("DifficultyStyle") == "Easiest" &&
                  later.Values().modeSettings.at("Taiko").at("Other") == "a b = c",
              "Choosing the option replaces its own entries only.");

        // Names the file cannot spell are refused when saving, and such a line costs only itself when reading.
        for (const auto &[mode, name, text] : {std::tuple{"Ta iko", "Style", "x"}, std::tuple{"Taiko", "Sty le", "x"},
                                               std::tuple{"Taiko", "", "x"}, std::tuple{"Taiko", "Style", "x\ny"}})
        {
            values = later.Values();
            values.modeSettings[mode][name] = text;
            Check(later.Save(values).has_value(), "A mode entry the file cannot spell is refused.");
        }
        { std::ofstream file(path); file << "[General]\nGlobalOffsetMs=-7\n[Mode.Ta iko]\nDifficultyStyle=x\n[Mode.Taiko]\nDifficultyTool=drum\n"; }
        Check(settings.Load().has_value() && settings.Values().globalOffsetMs == -7 &&
                  TaikoDifficultyBasis(settings.Values()) == DifficultyBasis{DifficultyTool::Drum, std::nullopt} &&
                  !settings.Values().modeSettings.contains("Ta iko"),
              "A section name the file cannot spell is warned about and the rest is read.");
    }

    // [Editor] keeps the chart editor's split height and row order. Every entry reads as something usable without a
    // warning and leaves the rest of the file as it was.
    void TestEditorEntries(const std::filesystem::path &path)
    {
        using enum EditorEffectRow;
        using Rows = EditorRowOrder::Rows;
        constexpr Rows Default{Timing, Speed, Volume, AudioEffects, HitSounds, Zones};
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings(path, assets);
        const std::string others = "[General]\nLanguage=en\nGlobalOffsetMs=-7\n\n[Pause]\nRewindMeasures=12\n"
                                   "\n[Keys.Taiko]\nLeftKat=68,70\n";
        // Reads the other options with the given [Editor] lines after them.
        const auto read = [&](const std::string &entries) {
            { std::ofstream file(path); file << others << entries; }
            Check(!settings.Load() && !settings.LoadWarning(), "An [Editor] entry never warns.");
            const OptionValues &values = settings.Values();
            Check(values.language == Language::English && values.globalOffsetMs == -7 && values.pauseRewindMeasures == 12,
                  "An [Editor] entry keeps the other options.");
            Check(values.modeKeys.at("Taiko").at("LeftKat") == std::vector<std::uint16_t>{68, 70},
                  "An [Editor] entry keeps the saved play keys.");
            return values.editor;
        };
        const EditorLayoutSettings defaults;
        Check(defaults.splitHeight == 360 && defaults.rowOrder.FromTop() == Default && defaults.previewLive,
              "The editor defaults.");
        Check(read("") == defaults, "An Option.ini without [Editor] reads as the defaults.");

        struct HeightCase { std::string text; int height; };
        for (const auto &item : std::vector<HeightCase>{
                 {"240", 240}, {"248", 248}, {"392", 392}, {"396", 396},       // Usable as they are.
                 {"239", 240}, {"397", 396}, {"-1", 240}, {"2147483647", 396}, // Just outside, and far.
                 {"243", 240}, {"244", 248}, {"395", 392},                     // Between two steps.
                 {"", 360}, {"abc", 360}, {"300.5", 360}, {"99999999999", 360}})
            Check(read("[Editor]\nSplitHeight=" + item.text + "\n").splitHeight == item.height, item.text.c_str());

        struct OrderCase { std::string text; Rows rows; };
        for (const auto &item : std::vector<OrderCase>{
                 {"Zones,HitSounds,AudioFX,Volume,Speed,Timing", {Zones, HitSounds, AudioEffects, Volume, Speed, Timing}},
                 {" Zones , Timing ", {Zones, Timing, Speed, Volume, AudioEffects, HitSounds}}, // Missing rows follow.
                 {"Later,Volume,,speed", {Volume, Timing, Speed, AudioEffects, HitSounds, Zones}}, // Unknown names.
                 {"Speed,Speed,Timing,Speed", {Speed, Timing, Volume, AudioEffects, HitSounds, Zones}}, // Repeated.
                 {"", Default}, {",", Default}, {"Later", Default}})
            Check(read("[Editor]\nRowOrder=" + item.text + "\n").rowOrder.FromTop() == item.rows, item.text.c_str());
        // Preview's switch is on unless the file says 0.
        struct LiveCase { std::string text; bool live; };
        for (const auto &item : std::vector<LiveCase>{{"0", false}, {"1", true}, {"", true}, {"abc", true}, {"2", true},
                                                      {"-1", true}, {"00", false}})
            Check(read("[Editor]\nPreviewLive=" + item.text + "\n").previewLive == item.live, item.text.c_str());
        // A list as long as a line may be.
        std::string longest;
        while (longest.size() < 8000)
            longest += "Zones,";
        Check(read("[Editor]\nRowOrder=" + longest + "\n").rowOrder.FromTop() ==
                  Rows{Zones, Timing, Speed, Volume, AudioEffects, HitSounds},
              "A long list of one row reads as that row first.");

        // Both come back after a save, and after the next save that changes another option.
        auto values = settings.Values();
        values.editor.splitHeight = MaxEditorSplitHeight;
        values.editor.rowOrder = EditorRowOrder(Rows{HitSounds, Timing, Zones, Speed, AudioEffects, Volume});
        values.editor.previewLive = false;
        Check(!settings.Save(values), "The editor arrangement must save.");
        values.globalOffsetMs = 5;
        Check(!settings.Save(values) && !settings.WriteFile(), "Another option must save.");
        OptionSettings reloaded(path, assets);
        Check(!reloaded.Load() && reloaded.Values().editor == values.editor && reloaded.Values().globalOffsetMs == 5,
              "The saved arrangement reads back.");
        values.editor.splitHeight = 250;
        Check(settings.Save(values).has_value() && settings.Values().editor.splitHeight == MaxEditorSplitHeight,
              "A height between two steps is refused and the one in use stays.");
    }

    [[nodiscard]] std::string FileText(const std::filesystem::path &path)
    {
        std::ifstream file(path, std::ios::binary);
        return std::string{std::istreambuf_iterator<char>(file), {}};
    }

    // An Option.ini written while the game still had FMOD: what only FMOD used is passed over without a warning, its ASIO
    // output is Automatic on the default device, and every other value is read as it is.
    void TestFormerAudioEntries(const std::filesystem::path &path, const BuiltInAssets &assets)
    {
        auto bad = path;
        bad += L".bad";
        std::error_code ignored;
        std::filesystem::remove(bad, ignored);
        const auto write = [&](const std::string &text) {
            std::ofstream file(path, std::ios::binary);
            file << text;
        };
        const std::string others = "MasterVolume=35\r\nMusicVolume=40\r\nEffectsVolume=70\r\nPhantomAudioBufferLength=128\r\n"
                                   "StrictClockSync=1\r\nMusicLoading=double\r\n";
        const auto file = [&](const std::string &audio) {
            return "[General]\r\nLanguage=en\r\nGlobalOffsetMs=-37\r\n\r\n[Audio]\r\n" + audio + others +
                   "\r\n[Controls]\r\nRestartKey=119\r\n\r\n[Keys.Taiko]\r\nLeftDon=83,71\r\nRightDon=76\r\n";
        };
        // Every value of that file but the output and the device, as one text to compare.
        const auto othersOf = [](const OptionValues &values) {
            const auto keysOf = [&](const char *const id) {
                const auto mode = values.modeKeys.find("Taiko");
                if (mode == values.modeKeys.end() || !mode->second.contains(id))
                    return std::string("none");
                std::string keys;
                for (const std::uint16_t key : mode->second.at(id))
                    keys += std::to_string(key) + ' ';
                return keys;
            };
            return std::format("{} offset {} volumes {} {} {} buffer {} clock {} music {} restart {} keys {}/ {}", LanguageCode(values.language),
                               values.globalOffsetMs, values.volumes.master, values.volumes.music, values.volumes.effects, values.audioBufferLength,
                               values.strictClockSync, values.musicLoading == MusicLoading::DoubleBuffer, values.restartKey, keysOf("LeftDon"),
                               keysOf("RightDon"));
        };
        const auto keepsTheOthers = [&](const OptionValues &values) {
            return othersOf(values) == "en offset -37 volumes 35 40 70 buffer 128 clock true music true restart 119 keys 83 71 / 76 ";
        };

        // FMOD on WASAPI: its device stays the chosen one.
        write(file("Middleware=FMOD\r\nOutput=WASAPI\r\nDriverIndex=2\r\nDriverName=Headphones\r\nDspBufferLength=64\r\n"));
        OptionSettings settings(path, assets);
        Check(!settings.Load() && !settings.LoadWarning() && !std::filesystem::exists(bad), "A file of the game with FMOD reads without a warning.");
        Check(keepsTheOthers(settings.Values()) && settings.Values().audioOutput == AudioOutputBackend::Wasapi &&
                  settings.Values().audioDriver == SavedAudioDriver{NamedAudioDriver{"Headphones", 2}},
              "The volumes, the offset, the keys, the output and its device are the file's.");
        Check(!settings.HasUnwrittenChanges(), "Nothing of that file has to be written anew.");

        // Whatever the two lines say, they are no longer the game's.
        for (const std::string former : {"Middleware=PhantomAudio\r\n", "Middleware=Wwise\r\n", "Middleware=\r\n", "DspBufferLength=300\r\n",
                                         "DspBufferLength=Default\r\n", "DspBufferLength=\r\n"})
        {
            write(file(former));
            Check(!settings.Load() && keepsTheOthers(settings.Values()), "A line only FMOD needed is passed over.");
        }

        // FMOD on ASIO.
        write(file("Middleware=FMOD\r\nOutput=ASIO\r\nDriverIndex=5\r\nDriverName=Studio ASIO\r\nDspBufferLength=64\r\n"));
        Check(!settings.Load() && !settings.LoadWarning() && !std::filesystem::exists(bad), "A file that names ASIO reads without a warning.");
        Check(settings.Values().audioOutput == AudioOutputBackend::Automatic &&
                  settings.Values().audioDriver == SavedAudioDriver{DefaultAudioDriver{}},
              "ASIO becomes Automatic on the default device.");
        Check(keepsTheOthers(settings.Values()), "The volumes, the offset and the keys stay.");
        Check(settings.HasUnwrittenChanges() && !settings.WriteFile(), "The exit writes what ASIO became.");
        const std::string written = FileText(path);
        for (const std::string_view former : {"FMOD", "Middleware", "ASIO", "\nDspBufferLength"})
            Check(written.find(former) == std::string::npos, "The written file has nothing of FMOD left.");
        Check(written.find("\r\nOutput=Automatic\r\nDriverIndex=-1\r\nDriverName=\r\n") != std::string::npos,
              "The written file names the output and the device it became.");
        OptionSettings nextRun(path, assets);
        Check(!nextRun.Load() && keepsTheOthers(nextRun.Values()) && !nextRun.HasUnwrittenChanges(), "The next run reads the same values.");
        // A later line counts, as for every value.
        write("[Audio]\nOutput=ASIO\nDriverName=Speakers\nOutput=WASAPI\n");
        Check(!settings.Load() && settings.Values().audioOutput == AudioOutputBackend::Wasapi &&
                  settings.Values().audioDriver == SavedAudioDriver{NamedAudioDriver{"Speakers", std::nullopt}},
              "An output named after ASIO is the one, with its device.");
    }

    // [Audio] PhantomAudioBufferLength: the device's own buffer (Default, a first run's) or a length up to the longest one.
    void TestBufferLengthEntries(const std::filesystem::path &path, const BuiltInAssets &assets)
    {
        static_assert(DspBufferLengths.size() == 6 && DspBufferLengths[0] == 32 && DspBufferLengths[1] == 64);
        static_assert(DspBufferLengths[2] == 128 && DspBufferLengths[5] == 1024);
        OptionSettings settings(path, assets);
        Check(OptionValues{}.audioBufferLength == AudioOwnDspBufferLength, "A first run asks for the device's own buffer.");
        { std::ofstream file(path, std::ios::binary); file << "[Audio]\nMusicVolume=40\n"; }
        Check(!settings.Load() && settings.Values().audioBufferLength == AudioOwnDspBufferLength && settings.Values().volumes.music == 40,
              "A file without a length asks for it too.");
        // Every length of the options, the device's own, and the numbers a device's list may hold: a least of 144 or
        // 576 samples, one above the longest length of the options, a length between two of them, and the two ends.
        std::vector<std::uint32_t> lengths(DspBufferLengths.begin(), DspBufferLengths.end());
        lengths.insert(lengths.end(), {AudioOwnDspBufferLength, 144, 576, 1152, 96, 160, 1, MaxDeviceBufferLength});
        for (const std::uint32_t length : lengths)
        {
            const std::string line = "PhantomAudioBufferLength=" + BufferLengthName(length);
            { std::ofstream file(path, std::ios::binary); file << "[Audio]\n" << line << "\nMusicVolume=40\n"; }
            Check(!settings.Load() && settings.Values().audioBufferLength == length, "A buffer length reads.");
            // Saved with another value, so the file is written anew.
            auto values = settings.Values();
            values.volumes.music = 43;
            Check(!settings.Save(values) && !settings.WriteFile(), "The file is written with the buffer length in use.");
            Check(FileText(path).find("\r\n" + line + "\r\n") != std::string::npos, "The written file has the same buffer length.");
            OptionSettings nextRun(path, assets);
            Check(!nextRun.Load() && nextRun.Values().audioBufferLength == length && nextRun.Values().volumes.music == 43,
                  "The next run reads the buffer length that was written.");
        }
        Check(BufferLengthName(AudioOwnDspBufferLength) == "Default" && BufferLengthName(128) == "128",
              "The device's own buffer is written as Default.");
        for (const std::string text : {"default", "0", "-1", "-144", "144.5", "abc", "144 samples", "65537", "999999",
                                       "4294967295", "4294967296", "99999999999999999999", ""})
        {
            { std::ofstream file(path, std::ios::binary); file << "[Audio]\nPhantomAudioBufferLength=" << text << "\nMusicVolume=40\n"; }
            const auto warning = settings.Load();
            Check(warning.has_value() && warning->find("Audio.PhantomAudioBufferLength") != std::string::npos,
                  "A buffer no device has is told in the load warning.");
            Check(settings.Values().audioBufferLength == AudioOwnDspBufferLength && settings.Values().volumes.music == 40,
                  "That length keeps the device's own buffer, and the other values of the file are read.");
        }
        for (const std::string text : {"0", "65537", "4294967295"})
        {
            { std::ofstream file(path, std::ios::binary); file << "[Audio]\nPhantomAudioBufferLength=" << text << "\n"; }
            const auto refusal = settings.Load();
            Check(refusal.has_value() &&
                      refusal->find("PhantomAudioBufferLength must be Default or 1 to 65536 samples.") != std::string::npos,
                  "The refusal names Default and the lengths that are read.");
        }
        // A length that is not saved through Option.ini is not saved by the options either.
        OptionValues tooLong = settings.Values();
        tooLong.audioBufferLength = MaxDeviceBufferLength + 1;
        Check(settings.Save(tooLong).has_value() && settings.Values().audioBufferLength == AudioOwnDspBufferLength,
              "A length past the longest one is not saved.");
    }

    // [Audio] StrictClockSync: 0 or 1, off on a first run.
    void TestClockSyncEntries(const std::filesystem::path &path, const BuiltInAssets &assets)
    {
        OptionSettings settings(path, assets);
        Check(!OptionValues{}.strictClockSync, "Strict clock sync is off on a first run.");
        for (const bool on : {true, false})
        {
            const std::string line = std::string("StrictClockSync=") + (on ? "1" : "0");
            { std::ofstream file(path, std::ios::binary); file << "[Audio]\n" << line << "\nMusicVolume=40\n"; }
            Check(!settings.Load() && settings.Values().strictClockSync == on, "StrictClockSync reads 0 and 1.");
            auto values = settings.Values();
            values.volumes.music = 44;
            Check(!settings.Save(values) && !settings.WriteFile(), "The file is written with the switch.");
            std::ifstream saved(path, std::ios::binary);
            const std::string written{std::istreambuf_iterator<char>(saved), {}};
            Check(written.find("\r\n" + line + "\r\n") != std::string::npos, "The written file has the same switch.");
            OptionSettings nextRun(path, assets);
            Check(!nextRun.Load() && nextRun.Values().strictClockSync == on, "The next run reads the switch that was written.");
        }
        for (const std::string text : {"on", "2", "-1", "true", ""})
        {
            { std::ofstream file(path, std::ios::binary); file << "[Audio]\nStrictClockSync=" << text << "\nMusicVolume=40\n"; }
            const auto warning = settings.Load();
            Check(warning.has_value() && warning->find("Audio.StrictClockSync") != std::string::npos,
                  "A value that is not 0 or 1 is told in the load warning.");
            Check(!settings.Values().strictClockSync && settings.Values().volumes.music == 40,
                  "That value leaves the switch off, and the other values of the file are read.");
        }
    }

    // [Audio] Output: WASAPIExclusive is saved and read beside the other outputs.
    void TestExclusiveOutputEntries(const std::filesystem::path &path, const BuiltInAssets &assets)
    {
        OptionSettings settings(path, assets);
        { std::ofstream file(path, std::ios::binary); file << "[Audio]\nOutput=WASAPIExclusive\nMusicVolume=40\n"; }
        Check(!settings.Load() && settings.Values().audioOutput == AudioOutputBackend::WasapiExclusive, "Output=WASAPIExclusive reads.");
        auto values = settings.Values();
        values.volumes.music = 45;
        Check(!settings.Save(values) && !settings.WriteFile(), "The file is written with the output.");
        std::ifstream saved(path, std::ios::binary);
        const std::string written{std::istreambuf_iterator<char>(saved), {}};
        Check(written.find("\r\nOutput=WASAPIExclusive\r\n") != std::string::npos, "The written file names WASAPIExclusive.");
        OptionSettings nextRun(path, assets);
        Check(!nextRun.Load() && nextRun.Values().audioOutput == AudioOutputBackend::WasapiExclusive, "The next run reads it.");
        for (const std::string text : {"Exclusive", "WASAPI Exclusive", "wasapiexclusive", "NoSound"})
        {
            { std::ofstream file(path, std::ios::binary); file << "[Audio]\nOutput=" << text << "\n"; }
            const auto warning = settings.Load();
            Check(warning.has_value() && warning->find("Output must be Automatic, WASAPI or WASAPIExclusive.") != std::string::npos &&
                      settings.Values().audioOutput == AudioOutputBackend::Automatic,
                  "Another name is refused with the names that are taken, and Automatic stays.");
        }
    }

    void TestInvalidOptionFallback(const std::filesystem::path &folder)
    {
        const auto path = folder / L"설정 오류.ini";
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings(path, assets);
        for (const std::string content : {"[General]\nLanguage=zz\n", "missing separator\n",
                                          "[Audio]\nOutput=uninstalled\n", "[Audio]\nPhantomAudioBufferLength=0\n",
                                          "[Audio]\nMusicLoading=triple\n", "[Display]\nDifficultyScale=stars\n",
                                          "[Display]\nDifficultyGoal=95\n", "[Display]\nDifficultyType=reading\n"})
        {
            auto previous = settings.Values();
            previous.audioDriver = NumberedAudioDriver{7};
            Check(!settings.Save(previous), "Could not prepare valid option values.");
            { std::ofstream file(path); file << content; }
            Check(settings.Load().has_value() && settings.LoadWarning().has_value() &&
                      settings.Values().audioDriver == SavedAudioDriver{},
                  "Failed reloads must publish defaults and retain a visible warning.");
            std::ifstream file(path);
            const std::string preserved{std::istreambuf_iterator<char>(file), {}};
            Check(preserved == content, "Invalid option files must remain available for user repair.");
        }
        Check(!settings.Save(settings.Values()) && !settings.LoadWarning(),
              "A successful user save must clear the startup warning.");
        // Every name Option.ini knows reads and writes back as the same value; a name it does not know keeps the
        // default and the next good file reads again.
        const std::vector<std::tuple<std::string, Language, AudioOutputBackend, WindowMode, RenderRateMode>> named{
            {"ko", Language::Korean, AudioOutputBackend::Automatic, WindowMode::Windowed, RenderRateMode::Display},
            {"en", Language::English, AudioOutputBackend::Wasapi, WindowMode::Borderless, RenderRateMode::DisplayDouble},
            {"ja", Language::Japanese, AudioOutputBackend::WasapiExclusive, WindowMode::Windowed, RenderRateMode::Unlimited}};
        for (const auto &[code, language, output, mode, rate] : named)
        {
            const std::string outputName{AudioOutputName(output).value_or("")};
            const std::string modeName = mode == WindowMode::Windowed ? "windowed" : "borderless";
            const std::string rateName = rate == RenderRateMode::Display ? "display"
                                         : rate == RenderRateMode::DisplayDouble ? "double" : "unlimited";
            const std::string text = "[General]\nLanguage=" + code + "\n[Display]\nWindowMode=" + modeName +
                                     "\nRenderRate=" + rateName + "\n[Audio]\nOutput=" + outputName + "\n";
            { std::ofstream file(path); file << text; }
            Check(!settings.Load() && settings.Values().language == language && settings.Values().audioOutput == output,
                  "Language and output names read.");
            Check(settings.Values().windowMode == mode && settings.Values().renderRate == rate,
                  "Window mode and render rate names read.");
            Check(!settings.Save(settings.Values()), "The named values save.");
            std::ifstream saved(path, std::ios::binary);
            const std::string written{std::istreambuf_iterator<char>(saved), {}};
            Check(written.find("Language=" + code + "\r\n") != std::string::npos &&
                      written.find("Output=" + outputName + "\r\n") != std::string::npos,
                  "The saved file names the same language and output.");
        }
        { std::ofstream file(path); file << "[Audio]\nOutput=NoSound\n"; }
        Check(settings.Load().has_value() && settings.Values().audioOutput == AudioOutputBackend::Automatic,
              "Option.ini never names NoSound; the output stays at its default.");
        { std::ofstream file(path); file << "[Audio]\nOutput=WASAPIExclusive\n"; }
        Check(!settings.Load() && settings.Values().audioOutput == AudioOutputBackend::WasapiExclusive,
              "A good output name reads after a refused one.");
        Check(!settings.Save(settings.Values()) && !settings.LoadWarning(), "The good values save again.");
        TestFormerAudioEntries(path, assets);
        TestBufferLengthEntries(path, assets);
        TestClockSyncEntries(path, assets);
        TestExclusiveOutputEntries(path, assets);
        // An existing file without the [Controls] section keeps the default restart key.
        { std::ofstream file(path); file << "[General]\nLanguage=en\n"; }
        Check(!settings.Load() && settings.Values().restartKey == DefaultRestartKey &&
                  settings.Values().skipKey == VK_SPACE,
              "Missing restart and skip key entries must read as backquote and Space.");
        for (const std::string content : {"[Controls]\nRestartKey=32\n", "[Controls]\nRestartKey=75\n",
                                          "[Controls]\nRestartKey=187\n", "[Controls]\nRestartKey=109\n",
                                          "[Controls]\nRestartKey=120\n"})
        {
            { std::ofstream file(path); file << content; }
            Check(settings.Load().has_value() && settings.Values().restartKey == DefaultRestartKey,
                  "A restart key on a fixed game control, a play key, the local offset -/+ or F9 must be refused.");
        }
        // A free key may replace Space as the skip key and is saved; Escape, F7, a play key or the restart key are
        // refused and only the skip key goes back to Space.
        { std::ofstream file(path); file << "[Controls]\nRestartKey=192\nSkipKey=119\n"; }
        Check(!settings.Load() && settings.Values().skipKey == VK_F8 &&
              settings.Values().restartKey == DefaultRestartKey,
              "A free skip key must be read.");
        Check(!settings.Save(settings.Values()) && !settings.Load() && settings.Values().skipKey == VK_F8,
              "The skip key must survive saving.");
        for (const std::string content : {"[Controls]\nSkipKey=27\n", "[Controls]\nSkipKey=118\n", "[Controls]\nSkipKey=75\n", "[Controls]\nSkipKey=107\n", "[Controls]\nSkipKey=120\n",
                                          "[Controls]\nRestartKey=119\nSkipKey=119\n"})
        {
            { std::ofstream file(path); file << content; }
            Check(settings.Load().has_value() && settings.Values().skipKey == VK_SPACE &&
                      settings.LoadWarning().value_or("").find("Controls.SkipKey") != std::string::npos,
                  "A skip key on Escape, F7, a play key, the local offset +, F9 or the restart key must go back to Space.");
        }
        Check(settings.Values().restartKey == VK_F8, "Refusing the skip key keeps a valid restart key.");
        TestPauseChoiceEntries(path);
        TestEditorEntries(path);
        OptionSettings unavailable(folder / "missing-directory" / "Option.ini", assets);
        Check(!unavailable.Load() && unavailable.Values().audioDriver == SavedAudioDriver{} &&
                  unavailable.HasUnwrittenChanges(),
              "A first run whose file cannot be made still starts with the defaults.");
        const auto notMade = unavailable.WriteFile();
        Check(notMade.has_value() && !notMade->empty() && unavailable.HasUnwrittenChanges(),
              "Its write at exit fails, says why and keeps the defaults unwritten.");
    }

    // The two keys of the file make one choice, in either order, and a saved choice comes back as it was.
    // Several Songs folders in Option.ini: names, places, order and choices come back; a file from before there were
    // several has its one folder; a line that cannot be used costs that folder only.
    void TestSongFolderSettings(const std::filesystem::path &folder, const BuiltInAssets &assets)
    {
        const auto file = folder / "song-folders.ini";
        const auto read = [&](const std::string &text)
        {
            std::ofstream(file, std::ios::binary) << text;
            OptionSettings settings(file, assets);
            const auto warning = settings.Load();
            return std::pair{settings.Values().songFolders, warning.has_value()};
        };
        OptionSettings settings(file, assets);
        auto values = settings.Values();
        const auto places = settings.SongPlaces();
        Check(!values.songFolders.Add({L"a=b | 연습; [x]", folder / L"연습 곡"}, places) && !values.songFolders.Add({L"Relative", "custom/songs"}, places),
              "Folders with any text for a name are taken.");
        values.songFolders.SetImport(1);
        values.songFolders.Show(SongFolders::Screen::Gameplay, 2);
        values.songFolders.Show(SongFolders::Screen::Editor, 1);
        Check(!settings.Save(values) && !settings.WriteFile(), "They are written.");
        OptionSettings again(file, assets);
        Check(!again.Load() && again.Values().songFolders == values.songFolders, "They come back with their order and choices.");
        const auto relative = (assets.ExecutableDirectory() / "custom/songs").lexically_normal();
        Check(again.SongsRoots() == std::vector{assets.UserSongsRoot(), folder / L"연습 곡", relative}, "Each leads to its place.");
        Check(again.SongsRoot() == folder / L"연습 곡" && again.ShownSongsRoot(SongFolders::Screen::Gameplay) == relative,
              "So do the one for new songs and the shown one.");
        // A build that knows one folder reads SongsPath: the folder new songs go to.
        std::ifstream written(file, std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(written), {}};
        written.close();
        Check(text.find("SongsPath=" + utf8::ToUtf8((folder / L"연습 곡").native()).value() + "\r\n") != std::string::npos,
              "An earlier build still finds the folder of new songs.");

        const auto [old, oldWarned] = read("[General]\nSongsPath=D:\\Old\\My songs\n");
        Check(!oldWarned && old == SongFolders::Of("D:\\Old\\My songs"), "An earlier file's folder is the only one.");
        const auto [empty, emptyWarned] = read("[General]\nSongsPath=\n");
        Check(!emptyWarned && empty == SongFolders{}, "Its empty path is the game's own folder.");
        const auto [some, someWarned] = read("[General]\nSongsPath=D:\\Other\n[Songs]\nFolder1=|Songs\nFolder2=D:\\A|A\n"
                                             "Folder3=D:\\B|a\nFolder4=D:\\A\\inside|C\nFolder5=no name\nFolder6=D:\\D|D\n"
                                             "ImportFolder=nobody\nShown=d\nEditorShown=C\n");
        const std::vector<SongFolder> taken{{L"Songs", {}}, {L"A", "D:\\A"}, {L"D", "D:\\D"}};
        Check(someWarned && some.All() == taken,
              "A taken name, a folder inside another and a line without a name are left out with a warning.");
        Check(some.ImportIndex() == 0 && some.Shown(SongFolders::Screen::Gameplay) == 2U && !some.Shown(SongFolders::Screen::Editor),
              "A choice of a folder that is not there is the first folder, or every folder.");

        // As many folders as there can be, and one more.
        std::string many = "[Songs]\n";
        for (std::size_t index = 1; index <= SongFolders::MaximumFolders + 1; ++index)
            many += "Folder" + std::to_string(index) + "=D:\\f" + std::to_string(index) + "|f" + std::to_string(index) + "\n";
        const auto last = std::to_string(SongFolders::MaximumFolders);
        const auto [full, fullWarned] = read(many + "ImportFolder=f" + last + "\nShown=f" + last + "\n");
        Check(fullWarned && full.All().size() == SongFolders::MaximumFolders && full.All().back().name == L"f" + std::to_wstring(SongFolders::MaximumFolders),
              "Folders past the limit are left out with a warning.");
        Check(full.ImportIndex() == SongFolders::MaximumFolders - 1 && full.Shown(SongFolders::Screen::Gameplay) == full.ImportIndex(),
              "The last one is chosen like any other.");
        OptionSettings whole(file, assets);
        static_cast<void>(whole.Load());
        auto touched = whole.Values();
        touched.globalOffsetMs = 1;
        Check(!whole.Save(touched) && !whole.WriteFile(), "All of them are written.");
        OptionSettings reread(file, assets);
        Check(!reread.Load() && reread.Values().songFolders == full, "They come back without a warning.");
    }

    // The drawer over a Canvas as a Scene holds it, for General's Songs folders: one Frame gives the pointer, the keys and
    // the typed text to the routers and the drawer in the Scenes' order.
    struct SongFolderScreen
    {
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings;
        AudioSystem audio;
        TextCatalog texts{assets};
        Visual2DCanvas canvas;
        SkinSetSelection skins{assets};
        const UiFonts fonts{assets};
        const UiTheme theme{fonts};
        OptionsPanel panel{canvas, audio, texts, settings, skins, theme};
        Visual2DInputRouter router;
        Visual2DKeyboardRouter keyboard;
        std::optional<std::filesystem::path> picked; // What the folder dialog answers.

        explicit SongFolderScreen(const std::filesystem::path &file) : settings(file, assets)
        {
            static_cast<void>(settings.Load());
            panel.SetFolderPicker([this] { return picked; });
            panel.Toggle();
            panel.Update(.2);
            Section(panel, canvas, "General");
        }
        void Frame(const InputState &input = {}, const std::optional<Point> at = {}, const bool down = false,
                   const bool changed = false, const std::span<const TextInputEvent> typed = {})
        {
            panel.Update(0);
            if (const auto field = panel.TakeFocusRequest())
                ui_modal::FocusField(keyboard, canvas, *field, nullptr);
            PointerInput pointer;
            pointer.available = at.has_value();
            pointer.position = at.value_or(Point{});
            pointer.leftButtonDown = down;
            pointer.leftButtonPressed = down && changed;
            pointer.leftButtonReleased = !down && changed;
            router.Process(canvas, pointer);
            const KeyboardCanvas entry{&canvas, &router, {}};
            const auto keys = keyboard.Process({&entry, 1}, {typed, nullptr});
            static_cast<void>(panel.ProcessInput(input, at, router.HoveredNode().value_or(NodeId{}), router, keys));
            for (const Action &action : canvas.TakeActions())
                static_cast<void>(panel.ProcessAction(action));
            canvas.Update(0);
        }
        Visual2DNode &Node(const std::string &name) { return FindNode(canvas.Root(), name); }
        Visual2DNode &Part(const std::size_t row, const char *part)
        {
            return Node("Options.SongFolders.Row." + std::to_string(row) + part);
        }
        void Click(Visual2DNode &node)
        {
            const auto at = Centre(node);
            Frame({}, at, true, true);
            Frame({}, at, false, true);
        }
        void Click(const std::string &name) { Click(Node("Options.SongFolders." + name)); }
        void ClickDialog(const std::string &name) { Click(Node("Options.SongFolder." + name)); }
        void Type(const std::vector<TextInputEvent> &typed, const std::uint16_t key = 0)
        {
            InputState input;
            if (key != 0)
                InputStateTestAccess::Key(input, key);
            Frame(input, {}, false, false, typed);
        }
        void Key(const std::uint16_t key) { Type({{TextInputEvent::EditKey{key, false, false, false}}}, key); }
        void Write(const std::wstring &text) { Type({{TextInputEvent::CompositionCommit{text}}}); }
        std::wstring Text(const std::string &name)
        {
            return std::wstring(Node(name).GetComponent<TextVisualComponent>()->Text());
        }
        std::wstring Name() { return std::wstring(ui_modal::FieldInput(Node("Options.SongFolder.Name")).Text()); }
        bool DialogOpen() { return Node("Options.SongFolder.Overlay").IsVisible(); }
        bool OkEnabled() { return Node("Options.SongFolder.Apply").IsEnabled(); }
        // The folders' names in order, the one with the golden star in brackets, as the list's rows show them.
        std::wstring Rows()
        {
            std::wstring rows;
            const auto &folders = settings.Values().songFolders;
            for (std::size_t row = 0; row < folders.All().size(); ++row)
            {
                const auto name = Text("Options.SongFolders.Row." + std::to_string(row) + ".Name");
                rows += (rows.empty() ? L"" : L" ") + (row == folders.ImportIndex() ? L"[" + name + L"]" : name);
            }
            return rows;
        }
        void Add(const std::filesystem::path &place, const std::wstring &name)
        {
            picked = place;
            Click("Add");
            ClickDialog("Browse");
            Frame();
            Write(name);
            Key(VK_RETURN);
        }
    };

    // Folders are added, changed, moved and removed one after another, and the next start of the game has them so.
    void TestSongFolderOptions(const std::filesystem::path &folder)
    {
        const auto file = folder / "SongFolderOptions.ini";
        const auto screenOwner = std::make_unique<SongFolderScreen>(file); // On the heap: tests keep their stack small.
        auto &screen = *screenOwner;
        const auto folders = [&]() -> const SongFolders & { return screen.settings.Values().songFolders; };
        Check(screen.Rows() == L"[Songs]" && !screen.Part(0, ".Remove").IsEnabled(), "The game's own folder alone cannot be removed.");
        Check(!screen.Node("Options.SongFolders.Up").IsEnabled() && !screen.Node("Options.SongFolders.Down").IsEnabled(),
              "Without a chosen row the arrows rest.");

        // Add: nothing to accept until a place is chosen; its name comes with it, selected, so typing replaces it.
        screen.Click("Add");
        Check(screen.DialogOpen() && !screen.OkEnabled() && screen.Name().empty(), "The window opens empty.");
        screen.Key(VK_RETURN);
        Check(screen.DialogOpen(), "Enter takes nothing yet.");
        screen.ClickDialog("Browse");
        Check(!screen.OkEnabled() && screen.DialogOpen(), "A cancelled folder dialog changes nothing.");
        screen.picked = folder / "Practice";
        screen.ClickDialog("Browse");
        Check(screen.Name() == L"Practice" && screen.OkEnabled(), "The place gives the folder its name.");
        screen.Frame();
        // An IME composition keeps Escape and Enter; the text it commits replaces the selected name.
        screen.Type({{TextInputEvent::CompositionUpdate{L"연", 1, 0, 0}}});
        screen.Type({{TextInputEvent::CompositionUpdate{}}, {TextInputEvent::CompositionEnd{}}}, VK_ESCAPE);
        Check(screen.DialogOpen(), "Escape in a composition ends only the composition.");
        screen.Type({{TextInputEvent::CompositionUpdate{L"연습", 2, 0, 0}}});
        screen.Type({{TextInputEvent::CompositionCommit{L"연습"}}, {TextInputEvent::CompositionEnd{}}}, VK_RETURN);
        Check(screen.DialogOpen() && screen.Name() == L"연습", "Enter that ends a composition does not accept the window.");
        screen.Key(VK_RETURN);
        Check(!screen.DialogOpen() && screen.Rows() == L"[Songs] 연습", "Enter accepts it, and the folder comes last.");
        Check(folders().All()[1].path == folder / "Practice", "It is at the chosen place.");

        // A name another folder has, in any case, and a place that meets another folder's.
        screen.picked = folder / "More";
        screen.Click("Add");
        screen.ClickDialog("Place");
        screen.Frame();
        screen.Write(L"SONGS");
        Check(!screen.OkEnabled() && screen.Text("Options.SongFolder.Error") == L"Name already used", "The name is another folder's.");
        screen.Key(VK_RETURN);
        Check(screen.DialogOpen() && folders().All().size() == 2, "Enter does not take it.");
        for (const auto &place : {folder / "Practice", folder / "Practice/inside", folder})
        {
            screen.picked = place;
            screen.ClickDialog("Browse");
            screen.Frame();
            screen.Write(L"Other");
            Check(!screen.OkEnabled() && screen.Text("Options.SongFolder.Error") == L"Overlaps another folder",
                  "The same place, one inside and one around another folder are refused.");
        }
        screen.picked = folder / "More";
        screen.ClickDialog("Browse");
        Check(screen.Name() == L"Other" && screen.OkEnabled() && screen.Text("Options.SongFolder.Error").empty(),
              "A typed name stays when the place changes.");
        screen.ClickDialog("Cancel");
        Check(!screen.DialogOpen() && screen.Rows() == L"[Songs] 연습", "Cancel leaves the list as it was.");

        // The key that closed the Windows dialog is not the window's too.
        screen.Click("Add");
        {
            InputState held;
            InputStateTestAccess::Key(held, VK_RETURN);
            const Action browse{screen.Node("Options.SongFolder.Browse").Id(), Action::Clicked{}, 0};
            static_cast<void>(screen.panel.ProcessAction(browse));
            screen.keyboard.Blur();
            static_cast<void>(screen.panel.ProcessInput(held, {}, {}, screen.router, KeyboardResult{}));
            Check(screen.DialogOpen(), "Enter still held from the folder dialog accepts nothing.");
        }
        screen.Frame();
        screen.Write(L"マラソン");
        screen.Key(VK_RETURN);
        const std::wstring longName(SongFolders::MaximumNameLength + 20, L'n');
        screen.Add(folder / "Long", longName);
        Check(folders().All().back().name.size() == SongFolders::MaximumNameLength, "The field holds the longest name and no more.");
        const auto shown = screen.Text("Options.SongFolders.Row.3.Name");
        Check(shown.size() < SongFolders::MaximumNameLength && shown.back() == L'…', "Its row shows as much as fits.");

        // The star, the arrows and the pencil.
        screen.Click(screen.Part(1, ".Star"));
        Check(folders().ImportIndex() == 1, "A star makes its folder the one for new songs.");
        screen.Click(screen.Part(2, ""));
        screen.Click("Up");
        screen.Click("Up");
        Check(folders().All()[0].name == L"マラソン" && !screen.Node("Options.SongFolders.Up").IsEnabled(), "The chosen folder moves to the top.");
        Check(folders().ImportFolder().name == L"연습", "The star stays with its folder.");
        screen.picked = folder / "Marathon";
        screen.Click(screen.Part(0, ".Edit"));
        Check(screen.DialogOpen() && screen.Name() == L"マラソン" && screen.OkEnabled(), "The pencil opens the folder as it is.");
        screen.ClickDialog("Browse");
        screen.ClickDialog("Apply");
        Check(folders().All()[0] == SongFolder{L"マラソン", folder / "Marathon"}, "Its place changes under its name.");
        screen.Click(screen.Part(2, ".Remove"));
        Check(folders().All().size() == 3 && folders().ImportFolder().name == L"マラソン",
              "New songs go to the first folder when theirs is removed.");

        // The next start of the game.
        Check(!screen.settings.WriteFile(), "The list is written.");
        {
            const auto next = std::make_unique<SongFolderScreen>(file);
            Check(!next->settings.LoadWarning() && next->settings.Values().songFolders == folders() && next->Rows() == screen.Rows(),
                  "The next start shows the same folders in the same order.");
        }
        for (int left = 3; left > 0; --left)
            screen.Click(screen.Part(0, ".Remove"));
        Check(screen.Rows() == L"[Songs]" && folders() == SongFolders{}, "After the last one the game's own folder is back.");
        // Its place chosen by hand is kept as the game's own, so it follows the game.
        screen.Add(folder / "Other", L"Other");
        screen.Click(screen.Part(0, ".Remove"));
        screen.Add(screen.assets.UserSongsRoot(), L"Mine");
        Check(folders().All().back() == SongFolder{L"Mine", {}}, "The game's own folder comes back under another name.");
    }

    // The list's size: it grows with the folders and pushes the sections under it, scrolls inside itself past six rows, and
    // stands right after the screen, the language or a drive changed.
    void TestSongFolderListSize(const std::filesystem::path &folder)
    {
        const auto screenOwner = std::make_unique<SongFolderScreen>(folder / "SongFolderListSize.ini");
        auto &screen = *screenOwner;
        const auto gap = [&] {
            const auto add = screen.Node("Options.SongFolders.Add").BoundsInCanvas();
            const auto next = screen.Node("Options.Section.Display").BoundsInCanvas();
            return add.y - next.y - next.height;
        };
        const float room = gap(), oneRow = screen.Node("Options.SongFolders.Frame").NodeSize().height;
        const float title = Top(screen.Node("Options.Section.General"));
        const auto save = [&](const std::size_t count) {
            auto values = screen.settings.Values();
            values.songFolders = {};
            for (std::size_t index = 1; index < count; ++index)
                Check(!values.songFolders.Add({L"f" + std::to_wstring(index), "E:/f" + std::to_string(index)}, screen.settings.SongPlaces()),
                      "Up to the limit folders are taken.");
            Check(!screen.settings.Save(values), "The folders are saved.");
            screen.Frame();
        };
        for (const std::size_t count : {std::size_t{4}, std::size_t{6}, SongFolders::MaximumFolders, std::size_t{2}, std::size_t{1}})
        {
            save(count);
            const float rows = static_cast<float>(std::min(count, OptionsSongFolders::VisibleRows));
            Check(std::abs(screen.Node("Options.SongFolders.Frame").NodeSize().height - (rows * (oneRow - 1) + 1)) < .01F,
                  "The list is as tall as its rows, six at most.");
            Check(std::abs(gap() - room) < .01F && std::abs(Top(screen.Node("Options.Section.General")) - title) < .01F,
                  "The next section keeps its distance under the list, and what stands above stays.");
        }

        save(SongFolders::MaximumFolders);
        Check(!screen.Node("Options.SongFolders.Add").IsEnabled(), "A full list takes no more.");
        auto &list = ui_kit::View(screen.Node("Options.SongFolders.List"));
        auto &body = ui_kit::View(screen.Node("Options.Viewport"));
        const auto wheel = [&](const Point at, const float delta) {
            InputState input;
            InputStateTestAccess::Wheel(input, delta);
            screen.Frame(input, at);
        };
        const auto over = Centre(screen.Node("Options.SongFolders.List"));
        wheel(over, -1);
        Check(list.Offset() > 0 && body.Offset() == 0, "The wheel over the list scrolls the list.");
        for (int turn = 0; turn < 60; ++turn)
            wheel(over, -1);
        Check(list.Offset() == list.MaximumOffset() && body.Offset() == 0, "At its end the wheel still is the list's.");
        screen.Click(screen.Part(SongFolders::MaximumFolders - 1, ""));
        const auto held = screen.settings.Values().songFolders.All().back();
        const auto view = screen.Node("Options.SongFolders.List").BoundsInCanvas();
        for (std::size_t row = SongFolders::MaximumFolders - 1; row > 0; --row)
        {
            screen.Click("Up");
            const auto box = screen.Part(row - 1, "").BoundsInCanvas();
            Check(box.y >= view.y - .01F && box.y + box.height <= view.y + view.height + .01F, "The moved row stays in view.");
        }
        Check(screen.settings.Values().songFolders.All().front() == held && list.Offset() == 0, "The last folder came to the top.");
        wheel(Centre(screen.Node("Options.Section.General")), -1);
        Check(body.Offset() > 0 && list.Offset() == 0, "Elsewhere the wheel scrolls the drawer.");
        wheel(Centre(screen.Node("Options.Viewport")), 20);

        // The window on a narrow screen, another language, and the drawer closed over it.
        save(2);
        screen.Click(screen.Part(1, ".Edit"));
        const auto window = [&] { return screen.Node("Options.SongFolder.Panel").BoundsInCanvas(); };
        const float width = window().width;
        screen.canvas.SetFixedLogicalSize({400, 720});
        screen.Frame();
        Check(window().width < width && std::abs(window().x + window().width / 2) < .01F, "A narrow screen scales the window, centred.");
        screen.canvas.SetFixedLogicalSize({1280, 720});
        screen.Frame();
        Check(std::abs(window().width - width) < .01F, "It is back at its size.");
        for (const auto language : {Language::Japanese, Language::Korean, Language::English})
        {
            screen.texts.SetLanguage(language);
            screen.panel.RefreshTexts();
            screen.Frame();
            Check(screen.DialogOpen() && screen.Name() == L"f1" && screen.OkEnabled(), "Another language keeps the window as it is.");
        }
        screen.panel.Toggle();
        screen.Frame();
        Check(!screen.DialogOpen() && screen.settings.Values().songFolders.All().size() == 2, "The drawer takes the window with it.");
        screen.panel.Toggle();
        screen.panel.Update(.2);

        // A drive that is away.
        const std::array<std::filesystem::path, 1> away{screen.settings.SongsRoots()[1]};
        screen.panel.ShowMissingSongsFolders(away);
        const auto place = screen.Text("Options.SongFolders.Row.1.Place");
        Check(place.ends_with(L" — not found") && !screen.Text("Options.SongFolders.Row.0.Place").ends_with(L"not found"),
              "Its row says so.");
        screen.panel.ShowMissingSongsFolders({});
        Check(!screen.Text("Options.SongFolders.Row.1.Place").ends_with(L"not found"), "Back again, it does not.");

        // Many times over: hidden rows are taken up again, so no node is left behind.
        save(3);
        screen.Click("Add");
        screen.ClickDialog("Cancel");
        const auto nodes = CountNodes(screen.canvas.Root());
        for (int round = 0; round < 100; ++round)
        {
            screen.Add(folder / "Again", L"Again");
            screen.Click(screen.Part(3, ".Star"));
            screen.Click("Up");
            screen.Click(screen.Part(2, ".Remove"));
        }
        Check(CountNodes(screen.canvas.Root()) == nodes && screen.Rows() == L"[Songs] f1 f2", "100 rounds leave the list and its nodes as they were.");
    }

    void TestSavedDrivers(const std::filesystem::path &folder, const BuiltInAssets &assets)
    {
        struct Case
        {
            std::string content;
            SavedAudioDriver driver;
        };
        const std::vector<Case> cases{
            {"", DefaultAudioDriver{}},
            {"DriverIndex=-1\n", DefaultAudioDriver{}},
            {"DriverIndex=-1\nDriverName=\n", DefaultAudioDriver{}},
            {"DriverIndex=0\n", NumberedAudioDriver{0}},
            {"DriverIndex=3\nDriverName=\n", NumberedAudioDriver{3}},
            {"DriverName=Headphones\n", NamedAudioDriver{"Headphones", std::nullopt}},
            {"DriverIndex=-1\nDriverName=Headphones\n", NamedAudioDriver{"Headphones", std::nullopt}},
            {"DriverIndex=2\nDriverName=Headphones\n", NamedAudioDriver{"Headphones", 2}},
            {"DriverName=Headphones\nDriverIndex=2\n", NamedAudioDriver{"Headphones", 2}},
            {"DriverName=Headphones\nDriverIndex=2\nDriverName=\n", NumberedAudioDriver{2}},
            {"DriverIndex=2\nDriverName=Headphones\nDriverIndex=-1\n", NamedAudioDriver{"Headphones", std::nullopt}},
        };
        const auto path = folder / "drivers.ini";
        for (const auto &item : cases)
        {
            std::string error;
            { std::ofstream file(path); file << "[Audio]\n" << item.content; }
            OptionSettings settings(path, assets);
            Check(!settings.Load() && settings.Values().audioDriver == item.driver, item.content.c_str());
            error = settings.Save(settings.Values()).value_or(std::string{});
            Check(error.empty() && !settings.WriteFile(), error.c_str());
            OptionSettings again(path, assets);
            Check(!again.Load() && again.Values().audioDriver == item.driver, item.content.c_str());
        }
        for (const std::string content : {"DriverIndex=-2\n", "DriverIndex=two\n", "DriverIndex=\n"})
        {
            { std::ofstream file(path); file << "[Audio]\n" << content << "DriverName=Headphones\n"; }
            OptionSettings settings(path, assets);
            const SavedAudioDriver named = NamedAudioDriver{"Headphones", std::nullopt};
            Check(settings.Load().has_value() && settings.Values().audioDriver == named,
                  "A bad number keeps its default and the name still counts.");
        }
    }

    void TestOptions(const std::filesystem::path &folder)
    {
        std::string error;
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings(folder / "Option.ini", assets);
        error = settings.Load().value_or(std::string{});
        Check(error.empty(), error.c_str());
        Check(!std::filesystem::exists(settings.Path()) && settings.HasUnwrittenChanges(),
              "A first load takes the defaults in memory and leaves the file to the exit.");
        Check(!settings.WriteFile() && std::filesystem::exists(settings.Path()) && settings.FileWrites() == 1,
              "The exit creates Option.ini with the defaults.");
        Check(!settings.WriteFile() && settings.FileWrites() == 1, "With nothing changed the exit writes nothing.");
        const auto systemLanguage = PRIMARYLANGID(GetUserDefaultUILanguage());
        const auto expectedLanguage = systemLanguage == LANG_KOREAN ? Language::Korean :
                                      systemLanguage == LANG_JAPANESE ? Language::Japanese : Language::English;
        Check(settings.Values().language == expectedLanguage,
              "First-run explanation language must follow supported Windows languages, otherwise English.");
        Check(!settings.Values().formerSkinSet && settings.Values().audioDriver == SavedAudioDriver{} &&
                  settings.Values().audioOutput == AudioOutputBackend::Automatic,
              "First-run settings must use only the current defaults.");
        auto values = settings.Values();
        values.formerSkinSet = L"한국어 Skin"; // As a former version left it.
        values.language = Language::English;
        values.audioOutput = AudioOutputBackend::Wasapi;
        values.audioDriver = NamedAudioDriver{"Headphones", 2};
        values.songFolders = SongFolders::Of(folder / L"한국어 Songs");
        error = settings.Save(values).value_or(std::string{});
        Check(error.empty(), error.c_str());
        Check(settings.HasUnwrittenChanges() && !settings.WriteFile(), "The exit writes the taken values.");
        OptionSettings restored(settings.Path(), assets);
        error = restored.Load().value_or(std::string{});
        Check(error.empty(), error.c_str());
        Check(restored.Values().songFolders == values.songFolders && restored.SongsRoot() == folder / L"한국어 Songs",
              "Unicode absolute Songs paths must persist in UTF-8 Option.ini.");
        TestSongFolderSettings(folder, assets);
        auto relative = restored.Values();
        relative.songFolders = SongFolders::Of(L"custom/Songs");
        Check(
            !restored.Save(relative) &&
                restored.SongsRoot() ==
                    (OptionSettings::NextToExecutable(assets).parent_path() / L"custom/Songs").lexically_normal(),
            "Relative Songs paths must use the executable directory, not the current working directory.");
        error = restored.Save(values).value_or(std::string{});
        Check(error.empty(), error.c_str());
        Check(restored.Values().formerSkinSet == values.formerSkinSet && restored.Values().audioDriver == values.audioDriver &&
              restored.Values().language == values.language,
              "Unicode skin, language and audio settings must survive another instance.");
        // The skin moved to Asset/Skins/skin.ini: only then its line leaves the file, and nothing else changes.
        restored.ForgetFormerSkinSet();
        Check(restored.HasUnwrittenChanges() && !restored.WriteFile(), "The exit writes the file without the skin.");
        OptionSettings moved(restored.Path(), assets);
        Check(!moved.Load() && !moved.Values().formerSkinSet, "A skin that moved is no longer in Option.ini.");
        Check(moved.Values().language == values.language && moved.Values().audioDriver == values.audioDriver,
              "The other settings stay as they were.");
        moved.ForgetFormerSkinSet();
        Check(!moved.HasUnwrittenChanges(), "With no former skin there is nothing to write.");
        TestSavedDrivers(folder, assets);
        {
            std::ofstream file(folder / "invalid.ini");
            file << "[Audio]\nDriverIndex=-5\n";
        }
        OptionSettings invalid(folder / "invalid.ini", assets);
        Check(invalid.Load().has_value() && invalid.Values().audioDriver == SavedAudioDriver{},
              "Malformed settings must not publish a partial candidate.");
        // Risk report item 11: one unusable value keeps its default; the other values of the file still count, and
        // the file as read is kept beside it before a save rewrites it.
        {
            std::ofstream file(folder / "one-bad.ini");
            file << "[Audio]\nDriverIndex=-5\nMusicVolume=40\nno separator here\n[Display]\nKeyBeamOpacity=30\n";
        }
        OptionSettings oneBad(folder / "one-bad.ini", assets);
        Check(oneBad.Load().has_value() && oneBad.Values().audioDriver == SavedAudioDriver{} &&
              oneBad.Values().volumes.music == 40,
              "An unusable value keeps its default while the other values of the file are read.");
        Check(oneBad.Values().keyBeamOpacity == 30 && oneBad.LoadWarning().value_or("").find("Audio.DriverIndex") != std::string::npos,
              "The warning names each value that kept its default.");
        Check(std::filesystem::exists(folder / "one-bad.ini.bad"), "The file as read is kept as Option.ini.bad.");
        values.audioDriver = NamedAudioDriver{"bad\nentry", 2};
        Check(restored.Save(values).has_value() && DriverNameOf(restored.Values().audioDriver) == "Headphones",
              "INI line injection must be rejected without changing values.");

        // The panel uses the existing audio system and real driver indices, not row indices.
        values = restored.Values();
        values.audioDriver = NamedAudioDriver{"Headphones", 2};
        error = settings.Save(values).value_or(std::string{});
        Check(error.empty(), error.c_str());
        TextCatalog texts{assets};
        texts.SetLanguage(values.language);
        AudioSystem audio;
        AudioConfig config;
        config.preferredBackend = values.audioOutput;
        Check(Done(audio.Initialize(config, &CreateBackend, &CreateClip), error), error.c_str());
        auto clip = Made(audio.LoadSound("test.wav"), error);
        Check(clip != nullptr, "Test clip must load.");

        Visual2DCanvas canvas;
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        std::optional<OptionsPanel> panelOwner(std::in_place, canvas, audio, texts, settings, skinSelection, theme);
        auto &panel = *panelOwner;
        panel.Toggle();
        panel.Update(0.2);
        Check(panel.IsVisible(), "The panel must finish its slide animation.");
        { std::ofstream file(settings.Path()); file << "[General]\nLanguage=zz\n"; }
        Check(settings.Load().has_value(), "Invalid language must trigger startup fallback.");
        panel.Update(0);
        Check(FindNode(canvas.Root(), "Options.Status").GetComponent<TextVisualComponent>()->Text().find(L"Using defaults") != std::wstring::npos,
              "The panel must expose the retained startup warning.");
        Check(!settings.Save(values), "Could not restore the option test fixture.");
        panel.Update(0);
        Section(panel, canvas, "Audio");
        // The driver list: Default first, then the devices by name alone.
        Check(Combo(canvas, "Options.Driver.Combo").Items() == (std::vector<std::wstring>{L"Default", L"Speakers", L"Headphones"}),
              "The driver list begins with Default and names devices without their numbers.");
        Check(panel.ProcessAction(Select(canvas, "Options.Driver.Combo", 1)) && backend->lastSetDriver == 0,
              "Driver selection must apply immediately.");
        Check(Combo(canvas, "Options.Driver.Combo").SelectedIndex() == 1 &&
                  settings.Values().audioDriver == SavedAudioDriver{NamedAudioDriver{"Speakers", 0}},
              "A chosen device is saved by name and shown.");
        Check(panel.ProcessAction(Select(canvas, "Options.Driver.Combo", 0)) && backend->usedDefault &&
                  settings.Values().audioDriver == SavedAudioDriver{DefaultAudioDriver{}} &&
                  Combo(canvas, "Options.Driver.Combo").SelectedIndex() == 0,
              "Default lets go of the chosen device: the engine goes to its default one and no device is saved.");
        Check(panel.ProcessAction(Select(canvas, "Options.Driver.Combo", 2)) && backend->lastSetDriver == 2 &&
                  Combo(canvas, "Options.Driver.Combo").SelectedIndex() == 2,
              "Sparse driver numbers must use the device's index rather than ComboBox row.");
        backend->rejectExclusive = true;
        Check(panel.ProcessAction(Select(canvas, "Options.Output.Combo", 1)) && audio.ActiveDriverIndex() == 2 &&
              settings.Values().audioOutput == AudioOutputBackend::Wasapi,
              "Rejected output must preserve the previous selection and persisted preferences.");
        backend->rejectExclusive = false;
        backend->aloneDevices = {{AudioOutputBackend::WasapiExclusive, 5, "Studio device", 48000, 2}};
        // Scroll-position geometry: the last popup row overlaps the driver field.
        // Exercise the real hit router so the lower field cannot steal this click.
        Visual2DInputRouter router;
        auto click = [&](Point position) {
            PointerInput input;
            input.position = position;
            input.leftButtonDown = input.leftButtonPressed = true;
            router.Process(canvas, input);
            input.leftButtonDown = input.leftButtonPressed = false;
            input.leftButtonReleased = true;
            router.Process(canvas, input);
            return canvas.TakeActions();
        };
        const auto bounds = FindNode(canvas.Root(), "Options.Output.Combo").BoundsInCanvas();
        static_cast<void>(click({bounds.x + bounds.width / 2, bounds.y + bounds.height / 2}));
        Check(Combo(canvas, "Options.Output.Combo").IsOpen(), "Output list must open through pointer input.");
        const auto actions = click({bounds.x + bounds.width / 2, bounds.y - 1.5F * 34.0F});
        Check(actions.size() == 1 && actions.front().source == FindNode(canvas.Root(), "Options.Output.Combo").Id() &&
              actions.front().SelectedIndex() == std::size_t{1},
              "The last popup row must receive clicks ahead of the driver field below it.");
        Check(panel.ProcessAction(actions.front()),
              "The last popup row must receive clicks ahead of the driver field below it.");
        Check(audio.ActiveOutput() == AudioOutputBackend::WasapiExclusive && backendCreations == 1 && clip->IsValid(),
              "Output switching must reuse the system and retain loaded clips without restart.");
        Check(Combo(canvas, "Options.Driver.Combo").Items() == (std::vector<std::wstring>{L"Default", L"Studio device"}),
              "Drivers must refresh from the selected output API only.");
        Check(settings.Values().audioDriver == SavedAudioDriver{NamedAudioDriver{"Studio device", 5}},
              "Successful switching must persist the new output's actual driver.");

        // Option.ini is written only at the game's exit (WriteFile), so a read-only file refuses nothing while the game
        // runs: values are taken in memory and the drawer's choices apply. Writing it fails, says why and keeps the values
        // unwritten and the file as it was; once it is writable the next write saves them.
        Check(!settings.WriteFile() && !settings.HasUnwrittenChanges(), "The values so far are written.");
        Check(SetFileAttributesW(settings.Path().c_str(), FILE_ATTRIBUTE_READONLY) != FALSE,
              "Test file must be made read-only.");
        const auto writtenBefore = std::filesystem::last_write_time(settings.Path());
        const auto writesBefore = settings.FileWrites();
        OptionValues louder = settings.Values();
        louder.volumes.music = louder.volumes.music == 100 ? 90 : 100;
        Check(!settings.Save(louder) && settings.Values().volumes == louder.volumes,
              "A read-only Option.ini still takes the values in memory.");
        Section(panel, canvas, "General");
        Check(panel.ProcessAction(Select(canvas, "Options.Language.Combo", 0)) &&
              texts.CurrentLanguage() == Language::Korean,
              "A language chosen while the file is read-only applies at once.");
        const auto unwritable = settings.WriteFile();
        Check(unwritable.has_value() && !unwritable->empty() && settings.HasUnwrittenChanges(),
              "Writing a read-only Option.ini fails, says why and keeps the values unwritten.");
        Check(std::filesystem::last_write_time(settings.Path()) == writtenBefore && settings.FileWrites() == writesBefore,
              "A failed write leaves the file as it was.");
        Check(SetFileAttributesW(settings.Path().c_str(), FILE_ATTRIBUTE_NORMAL) != FALSE,
              "Test file attributes must be restored.");
        Check(!settings.WriteFile() && !settings.HasUnwrittenChanges() && settings.FileWrites() == writesBefore + 1,
              "Once the file is writable, one write saves everything taken.");
        OptionSettings nextRun(settings.Path(), assets);
        Check(!nextRun.Load() && nextRun.Values().language == Language::Korean &&
              nextRun.Values().audioOutput == AudioOutputBackend::WasapiExclusive,
              "The next run must read the most recent successful settings.");
        Check(DriverIndexOf(nextRun.Values().audioDriver) == 5 && nextRun.Values().volumes == louder.volumes,
              "The next run must read the most recent successful settings.");
        backend->devices.clear();
        backend->driver = -1;
        panel.RefreshTexts();
        Check(!FindNode(canvas.Root(), "Options.Driver.Combo").IsEnabled() &&
              Combo(canvas, "Options.Driver.Combo").Items().size() == 1,
              "An empty device list must be explicit and non-selectable.");
        Section(panel, canvas, "Audio");
        TestPanelAppearanceAndClosing(panel, canvas, router);
        panelOwner.reset();
        clip.reset();
    }

    class TestWindow final : public IWindowControl
    {
      public:
        WindowResolution size{1280, 720};
        WindowMode mode{WindowMode::Windowed};
        std::optional<WindowPosition> placement;
        bool reject{};
        // Why Windows cannot describe the monitor; none lists two sizes.
        std::optional<std::string> listFailure;
        int resizes{}; // Accepted SetClientSize calls.
        int moves{};   // Accepted SetPosition calls.
        // The largest client Windows lets the window take (its maximum tracking size); none takes any size.
        std::optional<WindowResolution> largest;
        WindowResolution ClientSize() const noexcept override
        {
            return size;
        }
        // How many times the drawer asked for the monitor's sizes.
        mutable int listings{}; // style-allow(mutable): counter, the queries the const DisplayResolutions answered
        std::variant<std::vector<WindowResolution>, std::string> DisplayResolutions() const override
        {
            ++listings;
            if (listFailure)
                return *listFailure;
            return std::vector<WindowResolution>{{1280, 720}, {960, 540}};
        }
        std::optional<std::string> SetClientSize(WindowResolution value) override
        {
            if (reject)
                return "Injected resize failure";
            size = largest ? WindowResolution{std::min(value.width, largest->width),
                                              std::min(value.height, largest->height)}
                           : value;
            ++resizes;
            return std::nullopt;
        }
        WindowMode Mode() const noexcept override
        {
            return mode;
        }
        std::optional<std::string> SetMode(const WindowMode value) override
        {
            if (reject)
                return "Injected window mode failure";
            mode = value;
            return std::nullopt;
        }
        // A 1920x1080 monitor: centred without a position, and a position is kept on the monitor.
        std::optional<WindowResolution> MonitorSize() const noexcept override
        {
            return WindowResolution{1920, 1080};
        }
        WindowPosition Position() const noexcept override
        {
            const auto travelX = 1920 - static_cast<std::int32_t>(size.width);
            const auto travelY = 1080 - static_cast<std::int32_t>(size.height);
            if (!placement)
                return {travelX / 2, travelY / 2};
            return {std::clamp(placement->x, 0, travelX), std::clamp(placement->y, 0, travelY)};
        }
        std::optional<std::string> SetPosition(const std::optional<WindowPosition> value) override
        {
            if (reject)
                return "Injected move failure";
            placement = value;
            ++moves;
            return std::nullopt;
        }
    };
    // The Audio rows: the outputs, Default and only the lengths the device takes, a chosen buffer that plays at once, and the latency as the output tells it.
    void TestDeviceBufferOptions(const std::filesystem::path &folder)
    {
        const BuiltInAssets assets = InstallTestAssets();
        const auto path = folder / "DeviceBuffers.ini";
        { std::ofstream file(path, std::ios::binary); file << "[General]\nLanguage=en\n"; }
        OptionSettings settings(path, assets);
        std::string error;
        Check(!settings.Load() && settings.Values().audioBufferLength == AudioOwnDspBufferLength,
              "A first run starts with the device's own buffer.");
        AudioSystem audio;
        Check(Done(audio.Initialize({}, &CreateBackend, &CreateClip), error), "Initialize the device buffer audio fixture.");
        // The speaker of the design: shared periods from 128 to 480 frames in steps of 32.
        backend->lengths = AudioBufferLengths{480, 128, 480, 32};
        backend->buffer = 480;
        backend->latencyFrames = 1536;
        backend->supportsCorrection = true;
        TextCatalog texts{assets};
        texts.SetLanguage(settings.Values().language);
        Visual2DCanvas canvas;
        TestWindow window;
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        std::optional<OptionsPanel> panelOwner(std::in_place, canvas, audio, texts, settings, skinSelection, *themeOwner, &window);
        auto &panel = *panelOwner;
        panel.Toggle();
        panel.Update(.2);
        Section(panel, canvas, "Audio");
        const auto textOf = [&](const std::string_view name) {
            return std::wstring(FindNode(canvas.Root(), name).GetComponent<TextVisualComponent>()->Text());
        };
        const auto status = [&] { return textOf("Options.Status"); };

        Check(Combo(canvas, "Options.Output.Combo").Items() == (std::vector<std::wstring>{L"WASAPI", L"WASAPI Exclusive"}) &&
                  Combo(canvas, "Options.Output.Combo").SelectedIndex() == 0,
              "The outputs are WASAPI and WASAPI Exclusive, and the list shows WASAPI though Automatic is what is saved.");
        Check(Combo(canvas, "Options.Buffer.Combo").Items() == (std::vector<std::wstring>{L"Default", L"256 samples", L"128 samples"}) &&
                  Combo(canvas, "Options.Buffer.Combo").SelectedIndex() == 0,
              "The buffer list is Default and the lengths the device takes, longest first.");
        Check(textOf("Options.Latency.Label") == L"Latency" && textOf("Options.Latency.Value") == L"32" &&
                  textOf("Options.Latency.Unit") == L"ms",
              "The latency the output tells is shown in whole milliseconds.");

        // 128 samples: it plays at once and is saved.
        Check(panel.ProcessAction(Select(canvas, "Options.Buffer.Combo", 2)) && backend->buffer == 128 &&
                  settings.Values().audioBufferLength == 128,
              "A chosen buffer plays at once and is saved.");
        Check(Combo(canvas, "Options.Buffer.Combo").SelectedIndex() == 2 && textOf("Options.Latency.Value") == L"8" &&
                  status().empty(),
              "The list and the latency follow at once, with no notice.");
        Check(panel.ProcessAction(Select(canvas, "Options.Buffer.Combo", 0)) && backend->buffer == 480 &&
                  settings.Values().audioBufferLength == AudioOwnDspBufferLength,
              "Default opens the device's own buffer again.");
        Check(textOf("Options.Latency.Value") == L"30", "The latency follows the device's own buffer.");

        // The output tells another latency by itself, a moment after a change: the number follows at the next frame,
        // with no action and no refresh of the drawer.
        backend->latencyFrames = 1056;
        Check(textOf("Options.Latency.Value") == L"30", "The number stays until the drawer's next frame.");
        panel.Update(0);
        Check(textOf("Options.Latency.Value") == L"22" && textOf("Options.Latency.Unit") == L"ms",
              "The latency the output tells by itself is shown at the next frame.");
        backend->latencyFrames = 1056 + 20;
        panel.Update(0);
        Check(textOf("Options.Latency.Value") == L"22", "Frames that round to the same millisecond show the same number.");
        backend->latencyFrames = 1440;
        panel.Update(0);

        // A buffer the output refuses: the reason shows, and neither the saved value nor the list moves.
        backend->bufferRefusal = "The device is busy.";
        Check(panel.ProcessAction(Select(canvas, "Options.Buffer.Combo", 1)) && backend->buffer == 480 &&
                  settings.Values().audioBufferLength == AudioOwnDspBufferLength,
              "A refused buffer is not saved.");
        Check(status().find(L"busy") != std::wstring::npos && Combo(canvas, "Options.Buffer.Combo").SelectedIndex() == 0,
              "The refusal shows its reason and the list stays on what plays.");
        backend->bufferRefusal.reset();

        // Another device: the list follows what that one takes. One with its own block alone offers Default alone.
        backend->lengths = AudioBufferLengths{480, 480, 480, 1};
        panel.RefreshTexts();
        Check(Combo(canvas, "Options.Buffer.Combo").Items() == std::vector<std::wstring>{L"Default"},
              "A device that takes its own buffer alone offers Default alone.");
        // An output that does not tell its latency shows the dash and no unit.
        backend->latencyFrames = 0;
        panel.RefreshTexts();
        Check(textOf("Options.Latency.Value") == L"\u2014" && textOf("Options.Latency.Unit").empty(),
              "An output that tells no latency shows a dash.");

        // WASAPI Exclusive: chosen, it is asked of the audio system and saved. While the device is held there is no notice.
        const auto standsIn = [&] { return status().find(L"unavailable") != std::wstring::npos; };
        Check(panel.ProcessAction(Select(canvas, "Options.Output.Combo", 1)) && backend->requested == AudioOutputBackend::WasapiExclusive &&
                  settings.Values().audioOutput == AudioOutputBackend::WasapiExclusive,
              "WASAPI Exclusive is asked of the audio system at once and saved.");
        Check(Combo(canvas, "Options.Output.Combo").SelectedIndex() == 1 && !standsIn(), "A device that is held alone shows no notice.");
        // The device stops being held by itself (it was lost): at the next frame the notice names the output that plays.
        backend->cannotHold = true;
        panel.Update(0);
        Check(standsIn() && status().find(L"WASAPI") != std::wstring::npos && status().find(L"Exclusive") == std::wstring::npos,
              "A device that cannot be held alone is told, with the output that plays in its place.");
        Check(Combo(canvas, "Options.Output.Combo").SelectedIndex() == 1, "The list still shows what was asked for.");
        // The game lets go of it itself and takes it again (its window goes behind another program's and comes back),
        // again and again, and the device still cannot be held: the notice stays, at every frame.
        for (int visit = 0; visit < 50; ++visit)
        {
            backend->held = visit % 2 != 0;
            panel.Update(0);
            Check(standsIn(), "The notice of a device that cannot be held does not come and go with the window.");
        }
        // It can be held again: no notice. From here the game letting go of it is no stand-in, and tells nothing.
        backend->cannotHold = false;
        panel.Update(0);
        Check(!standsIn() && audio.ActiveOutput() == AudioOutputBackend::WasapiExclusive, "Held again, nothing is told.");
        for (int visit = 0; visit < 50; ++visit)
        {
            backend->held = visit % 2 != 0;
            panel.Update(0);
            Check(!standsIn(), "While the game lets go of a device it can hold, nothing is told.");
        }
        Check(backend->held && audio.ActiveOutput() == AudioOutputBackend::WasapiExclusive, "The device is held at the end.");
        Check(panel.ProcessAction(Select(canvas, "Options.Output.Combo", 0)) && settings.Values().audioOutput == AudioOutputBackend::Wasapi,
              "Back to WASAPI.");

        // Strict clock sync: off on a first run. Turning it on reaches the audio system at once and is saved.
        auto &clockSync = FindNode(canvas.Root(), "Options.ClockSync.Switch");
        const auto turn = [&](const bool on) {
            Action action;
            action.source = clockSync.Id();
            action.change = Action::ValueCommitted{on ? 1.0 : 0.0};
            return panel.ProcessAction(action);
        };
        const auto shows = [&](const bool on) {
            const auto &control = ui_kit::SwitchOf(clockSync);
            return control.IsOn() == on && control.Caption() == (on ? L"ON" : L"OFF");
        };
        Check(textOf("Options.ClockSync.Label") == L"Strict clock sync" && clockSync.IsEnabled(),
              "Strict clock sync is a row with a switch.");
        Check(shows(false) && !settings.Values().strictClockSync, "It starts off.");
        Check(turn(true) && backend->corrects && settings.Values().strictClockSync,
              "Turned on, the audio system corrects its clock at once and the choice is saved.");
        Check(shows(true), "The switch shows ON.");
        Check(turn(false) && !backend->corrects && !settings.Values().strictClockSync,
              "Turned off, it stops at once and that is saved.");
        Check(shows(false), "The switch shows OFF.");
        // A refusal: the reason shows, nothing is saved and the switch shows what still holds.
        backend->correctionRefusal = "The output is busy.";
        Check(turn(true) && !backend->corrects && !settings.Values().strictClockSync,
              "A refused change is not saved.");
        Check(shows(false) && status().find(L"busy") != std::wstring::npos, "The refusal shows its reason and the switch stays off.");
        backend->correctionRefusal.reset();
        Check(turn(true) && shows(true), "On again once the output takes it.");
        // An audio system that cannot correct its clock: the row is dimmed, takes no click, and the saved choice stays.
        backend->supportsCorrection = false;
        panel.RefreshTexts();
        const Color dimmed = FindNode(canvas.Root(), "Options.ClockSync.Label").GetComponent<TextVisualComponent>()->TextColor();
        Check(!clockSync.IsEnabled() && shows(true) && settings.Values().strictClockSync,
              "Without clock correction the switch is disabled and the saved choice is kept.");
        backend->supportsCorrection = true;
        panel.RefreshTexts();
        const Color lit = FindNode(canvas.Root(), "Options.ClockSync.Label").GetComponent<TextVisualComponent>()->TextColor();
        Check(clockSync.IsEnabled() && dimmed.alpha < lit.alpha, "The label is dimmed with the switch and lit again with it.");
        // Stress: 2,000 turns of the switch, each applied and saved.
        for (int round = 0; round < 2000; ++round)
            Check(turn(round % 2 == 0), "A turn of the switch is taken every time.");
        Check(!backend->corrects && !settings.Values().strictClockSync && shows(false), "After 2,000 turns the last one holds.");

        // Stress: 2,001 buffer choices in turn (Default, 256, 128, ...), each applied and saved; the last is 128.
        backend->lengths = AudioBufferLengths{480, 128, 480, 32};
        panel.RefreshTexts();
        constexpr int Choices = 2001;
        const auto begin = std::chrono::steady_clock::now();
        for (int round = 0; round < Choices; ++round)
            Check(panel.ProcessAction(Select(canvas, "Options.Buffer.Combo", static_cast<std::size_t>(round % 3))),
                  "A buffer choice is taken every time.");
        const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - begin;
        Check(backend->buffer == 128 && settings.Values().audioBufferLength == 128,
              "After 2,001 choices the last one plays and is saved.");
        std::printf("Options device buffer stress: %d choices in %.4g ms.\n", Choices, spent.count());
        panelOwner.reset();
    }

    // The buffer list: Default, the lengths of the options the device
    // opens, and the device's least. Another output or device shows its own list, also when the audio system goes to
    // it by itself. A saved length the device does not open stays saved: the list shows the length that plays, and
    // the saved one plays again on a device that has it.
    void TestDeviceBufferLists(const std::filesystem::path &folder)
    {
        const BuiltInAssets assets = InstallTestAssets();
        const auto path = folder / "DeviceBufferLists.ini";
        { std::ofstream file(path, std::ios::binary); file << "[General]\nLanguage=en\n"; }
        OptionSettings settings(path, assets);
        std::string error;
        Check(!settings.Load(), "Load the device buffer list fixture.");
        AudioSystem audio;
        Check(Done(audio.Initialize({}, &CreateBackend, &CreateClip), error), "Initialize the device buffer list audio fixture.");
        // The two devices of the fixture (Speakers 0, Headphones 2), shared and held alone, at 48 kHz with a period of
        // 480 frames. Shared: Speakers open 128 frames and every 32 more, Headphones 32 and every 16 more. Held alone:
        // Speakers open any length from 144 (3 ms), Headphones their own period only.
        constexpr int Speakers = 0;
        constexpr AudioBufferLengths SharedSpeakers{480, 128, 480, 32}, SharedHeadphones{480, 32, 480, 16};
        constexpr AudioBufferLengths AloneSpeakers{480, 144, 480, 1}, AloneHeadphones{480, 480, 480, 1};
        const auto devices = [=](const AudioOutputBackend output, const int driver) {
            if (output == AudioOutputBackend::WasapiExclusive)
                return driver == Speakers ? AloneSpeakers : AloneHeadphones;
            return driver == Speakers ? SharedSpeakers : SharedHeadphones;
        };
        backend->lengthsOf = devices;
        backend->Reopen();
        TextCatalog texts{assets};
        texts.SetLanguage(settings.Values().language);
        Visual2DCanvas canvas;
        TestWindow window;
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        std::optional<OptionsPanel> panelOwner(std::in_place, canvas, audio, texts, settings, skinSelection, *themeOwner, &window);
        auto &panel = *panelOwner;
        panel.Toggle();
        panel.Update(.2);
        Section(panel, canvas, "Audio");
        using Rows = std::vector<std::wstring>;
        const auto rows = [&] { return Combo(canvas, "Options.Buffer.Combo").Items(); };
        const auto chosen = [&] { return rows()[Combo(canvas, "Options.Buffer.Combo").SelectedIndex()]; };
        const auto saved = [&] { return settings.Values().audioBufferLength; };
        // The three lengths at once: the one that plays, the saved one, and the row the list shows as chosen.
        struct Lengths
        {
            std::uint32_t plays{};
            std::uint32_t saved{};
            std::wstring chosen;
            bool operator==(const Lengths &) const = default;
        };
        const auto lengths = [&] { return Lengths{backend->buffer, saved(), chosen()}; };
        const auto pick = [&](const std::string_view combo, const std::size_t row) { return panel.ProcessAction(Select(canvas, combo, row)); };
        // Rows of the lists: Output is WASAPI, WASAPI Exclusive; Driver is Default, Speakers, Headphones.
        constexpr std::size_t Shared = 0, Alone = 1, SpeakersRow = 1, HeadphonesRow = 2;
        constexpr std::string_view Output = "Options.Output.Combo", Driver = "Options.Driver.Combo", Buffer = "Options.Buffer.Combo";
        // Another device under the same output and device: what the list would be on it.
        const auto listOn = [&](const AudioBufferLengths &device) {
            backend->lengthsOf = [device](AudioOutputBackend, int) { return device; };
            backend->Reopen();
            panel.RefreshTexts();
            return rows();
        };

        // The lists, with Default saved. Shared speakers: a least that is a length of the options is there once.
        Check(rows() == Rows{L"Default", L"256 samples", L"128 samples"} && chosen() == L"Default" && backend->buffer == 480,
              "Shared, a device with a least of 128 offers Default, 256 and 128.");
        Check(listOn({480, 144, 480, 1}) == Rows{L"Default", L"256 samples", L"144 samples"},
              "Held alone, a device with a least of 144 offers Default, 256 and its 144.");
        Check(listOn({480, 32, 480, 16}) == (Rows{L"Default", L"256 samples", L"128 samples", L"64 samples", L"32 samples"}),
              "A device with a least of 32 offers every length of the options under its own.");
        Check(listOn({480, 480, 480, 1}) == Rows{L"Default"}, "A device whose least is its own buffer offers Default alone.");
        Check(listOn({256, 128, 256, 1}) == Rows{L"Default", L"128 samples"},
              "A length of the options that is the device's own is the Default row and no row of its own.");
        Check(listOn({1920, 576, 1920, 1}) == Rows{L"Default", L"1024 samples", L"576 samples"},
              "At 192 kHz the least is 576 samples and stands under the lengths of the options that open.");
        Check(listOn({3840, 1152, 3840, 1}) == Rows{L"Default", L"1152 samples"},
              "A least above every length of the options is offered by itself.");
        Check(listOn({441, 133, 441, 1}) == Rows{L"Default", L"256 samples", L"133 samples"},
              "The least is the device's number, whatever it is.");
        Check(listOn({512, 1, std::numeric_limits<std::uint32_t>::max(), 1}) ==
                  (Rows{L"Default", L"1024 samples", L"256 samples", L"128 samples", L"64 samples", L"32 samples"}),
              "An output that takes any length (no device) offers the lengths of the options and no least.");
        Check(chosen() == L"Default" && saved() == AudioOwnDspBufferLength, "Nothing was chosen meanwhile.");
        backend->lengthsOf = devices;
        backend->Reopen();
        panel.RefreshTexts();

        // The device changes while the output stays (Driver is Default: Windows has another default device, and the
        // audio system follows it). The rows follow at the drawer's next frame; nothing is saved by it.
        constexpr int Headphones = 2, Interface = 4;
        backend->lengthsOf = [=](const AudioOutputBackend output, const int driver) {
            return driver == Interface ? AudioBufferLengths{480, 144, 480, 1} : devices(output, driver);
        };
        const auto defaultDevice = [&](const int driver) {
            backend->driver = driver;
            backend->Reopen();
        };
        const auto driverSaved = [&] { return !std::holds_alternative<DefaultAudioDriver>(settings.Values().audioDriver); };
        auto &bufferList = Combo(canvas, Buffer);
        defaultDevice(Headphones);
        Check(rows() == Rows{L"Default", L"256 samples", L"128 samples"}, "The rows are those of the last frame until the next one.");
        panel.Update(0);
        Check(rows() == (Rows{L"Default", L"256 samples", L"128 samples", L"64 samples", L"32 samples"}) && chosen() == L"Default",
              "Another default device with a least of 32 shows its list at the next frame, the output being the same.");
        Check(Combo(canvas, Driver).SelectedIndex() == 0 && !driverSaved() && saved() == AudioOwnDspBufferLength,
              "The driver row stays Default and nothing is saved.");
        Check(pick(Buffer, 3) && lengths() == Lengths{64, 64, L"64 samples"}, "64 samples on that device.");
        // A device that was not there is plugged in and becomes the default one: its name is in the driver list.
        backend->devices.push_back({AudioOutputBackend::Wasapi, Interface, "Interface", 48000, 2});
        defaultDevice(Interface);
        panel.Update(0);
        Check(rows() == Rows{L"Default", L"256 samples", L"144 samples"} && chosen() == L"144 samples" && saved() == 64,
              "A device with a least of 144 shows its list and the 144 that plays for the saved 64.");
        Check(Combo(canvas, Driver).Items() == (Rows{L"Default", L"Speakers", L"Headphones", L"Interface"}) &&
                  Combo(canvas, Driver).SelectedIndex() == 0 && !driverSaved(),
              "The driver list has the new device, and the Default row stays chosen.");
        // Nothing changes: nothing is drawn again. A list that is open stays open through the frames (new rows close it).
        Check(bufferList.Open(canvas.Overlays()), "Open the buffer list.");
        for (int frame = 0; frame < 300; ++frame)
            panel.Update(0);
        Check(bufferList.IsOpen() && rows() == Rows{L"Default", L"256 samples", L"144 samples"},
              "While the device stays the rows are not made again.");
        // The device changes under the open list: the list closes with the old rows, so no row of it can be chosen
        // for a length of the new list.
        defaultDevice(Speakers);
        panel.Update(0);
        Check(!bufferList.IsOpen() && rows() == Rows{L"Default", L"256 samples", L"128 samples"} && chosen() == L"128 samples",
              "A device that changes under the open list closes it and shows its own rows.");
        Check(saved() == 64 && backend->buffer == 128, "The saved length stays while the speakers play their least for it.");
        // The drawer is closed while the device changes: it shows the device's rows when it opens.
        panel.Toggle();
        panel.Update(.2);
        Check(!panel.IsVisible(), "The drawer is closed.");
        defaultDevice(Headphones);
        for (int frame = 0; frame < 3; ++frame)
            panel.Update(0);
        panel.Toggle();
        panel.Update(.2);
        Check(rows() == (Rows{L"Default", L"256 samples", L"128 samples", L"64 samples", L"32 samples"}) && chosen() == L"64 samples",
              "A drawer opened after the device changed shows that device's rows and the saved 64 that plays again.");
        // The device changes while the game lets go of a device it holds alone: the rows stay until it is held again,
        // then they are those of the device that is held.
        Check(pick(Output, Alone) && rows() == Rows{L"Default", L"256 samples", L"144 samples"} && chosen() == L"144 samples",
              "Held alone, the speakers play 144 for the saved 64.");
        Check(!audio.SetExclusiveOutputHeld(false), "The game lets go of the device.");
        defaultDevice(Headphones);
        for (int frame = 0; frame < 3; ++frame)
            panel.Update(0);
        Check(rows() == Rows{L"Default", L"256 samples", L"144 samples"} && chosen() == L"144 samples" && backend->buffer == 64,
              "While the game lets go of the device the rows stay, whatever the shared output plays on.");
        Check(!audio.SetExclusiveOutputHeld(true), "The game takes the device again.");
        panel.Update(0);
        Check(rows() == Rows{L"Default"} && lengths() == Lengths{480, 64, L"Default"},
              "Held again on the other device, the rows are that device's.");
        Check(pick(Output, Shared) && pick(Buffer, 0), "Back to the shared speakers and their own buffer.");
        Check(saved() == AudioOwnDspBufferLength && !driverSaved(), "Default is saved for the buffer, and still for the driver.");
        backend->lengthsOf = devices;
        backend->Reopen();
        panel.RefreshTexts();

        // The least of a device held alone is chosen, plays and is saved as its number; the next run reads it.
        Check(pick(Output, Alone) && rows() == Rows{L"Default", L"256 samples", L"144 samples"} && chosen() == L"Default",
              "Another output shows the list of the device as that output opens it.");
        Check(pick(Buffer, 2) && lengths() == Lengths{144, 144, L"144 samples"},
              "The device's least is chosen, plays and is saved.");
        const auto written = [&] {
            Check(!settings.WriteFile(), "Write Option.ini.");
            std::ifstream file(path, std::ios::binary);
            return std::string{std::istreambuf_iterator<char>(file), {}};
        };
        Check(written().find("\r\nPhantomAudioBufferLength=144\r\n") != std::string::npos, "Option.ini has the least as its number.");
        {
            OptionSettings nextRun(path, assets);
            Check(!nextRun.Load() && nextRun.Values().audioBufferLength == 144, "The next run starts with the saved least.");
        }
        // The same length on a device that has no such one: shared, 144 opens the next one up (128 + 32), which is no
        // length of the list and gets a row. The saved length stays.
        Check(pick(Output, Shared) && backend->buffer == 160 && saved() == 144,
              "A device without the saved length opens the nearest it has, and the saved length stays.");
        Check(rows() == (Rows{L"Default", L"256 samples", L"160 samples", L"128 samples"}) && chosen() == L"160 samples",
              "The length that plays has a row and is the one shown.");
        // A device that opens its own buffer for it: Default is shown, and still nothing is saved.
        Check(pick(Output, Alone) && pick(Driver, HeadphonesRow) && lengths() == Lengths{480, 144, L"Default"},
              "A device that has its own buffer alone plays it.");
        Check(rows() == Rows{L"Default"} && chosen() == L"Default", "The device's own buffer is the Default row.");
        Check(pick(Driver, SpeakersRow) && lengths() == Lengths{144, 144, L"144 samples"},
              "Back on the device that has the saved length, it plays again.");

        // 32 saved on a device that has it, then a device whose least is 144, then the first device again.
        Check(pick(Output, Shared) && pick(Driver, HeadphonesRow) && lengths() == Lengths{144, 144, L"144 samples"},
              "A device with a step of 16 opens the saved 144 as it is.");
        Check(rows() == (Rows{L"Default", L"256 samples", L"144 samples", L"128 samples", L"64 samples", L"32 samples"}),
              "It has its row between the lengths of the options.");
        Check(pick(Buffer, 5) && lengths() == Lengths{32, 32, L"32 samples"},
              "32 samples is chosen on the device that has it.");
        Check(rows() == (Rows{L"Default", L"256 samples", L"128 samples", L"64 samples", L"32 samples"}),
              "A length that no longer plays has no row any more.");
        Check(pick(Output, Alone) && pick(Driver, SpeakersRow) && lengths() == Lengths{144, 32, L"144 samples"},
              "A device whose least is 144 opens 144 for the saved 32.");
        Check(rows() == Rows{L"Default", L"256 samples", L"144 samples"} && chosen() == L"144 samples",
              "The list shows 144, the length that plays, and not the first row.");
        Check(written().find("\r\nPhantomAudioBufferLength=32\r\n") != std::string::npos, "Option.ini still has 32.");
        Check(pick(Output, Shared) && lengths() == Lengths{128, 32, L"128 samples"},
              "Shared, the same speakers open their least of 128 for it.");
        Check(pick(Driver, HeadphonesRow) && lengths() == Lengths{32, 32, L"32 samples"},
              "Back on the first device the saved 32 plays again.");
        // The Default row on a device that plays another length for the saved one: its own buffer plays and is saved.
        Check(pick(Output, Alone) && pick(Driver, SpeakersRow) && lengths() == Lengths{144, 32, L"144 samples"},
              "144 plays for the saved 32 on the speakers held alone.");
        Check(pick(Buffer, 0), "Default is chosen while 144 plays for the saved 32.");
        Check(backend->buffer == 480 && saved() == AudioOwnDspBufferLength && chosen() == L"Default",
              "Only a choice in the list changes what is saved.");
        Check(pick(Buffer, 2) && saved() == 144 && backend->buffer == 144, "144 again, on the speakers held alone.");

        // The game lets go of the device (its window is behind another program's): the shared output plays 160 for
        // the saved 144 meanwhile, and the list stays the one of the device as it is held. Nothing is saved.
        const auto standsIn = [&] {
            return std::wstring(FindNode(canvas.Root(), "Options.Status").GetComponent<TextVisualComponent>()->Text()).find(L"unavailable") !=
                   std::wstring::npos;
        };
        for (int visit = 0; visit < 50; ++visit)
        {
            Check(!audio.SetExclusiveOutputHeld(visit % 2 != 0), "The game lets go of the device and takes it again.");
            Check(backend->buffer == (visit % 2 != 0 ? 144U : 160U), "Shared plays the nearest length while the device is let go.");
            panel.Update(0);
            Check(rows() == Rows{L"Default", L"256 samples", L"144 samples"} && chosen() == L"144 samples",
                  "While the game lets go of the device the list stays that of the device held alone.");
            Check(saved() == 144 && !standsIn(), "Letting go saves nothing and tells nothing.");
        }
        Check(backend->held && audio.ActiveOutput() == AudioOutputBackend::WasapiExclusive, "The device is held at the end.");
        // The device cannot be held alone (another program has it): shared plays in its place, by no choice of the
        // game, and the list is the shared one with the length that plays. The saved length stays; held again, it plays.
        backend->cannotHold = true;
        backend->Reopen();
        panel.Update(0);
        Check(standsIn() && rows() == (Rows{L"Default", L"256 samples", L"160 samples", L"128 samples"}) && chosen() == L"160 samples",
              "A device that cannot be held shows the list of the output that plays in its place.");
        Check(saved() == 144 && settings.Values().audioOutput == AudioOutputBackend::WasapiExclusive, "The saved output and length stay.");
        backend->cannotHold = false;
        backend->Reopen();
        panel.Update(0);
        Check(!standsIn() && rows() == Rows{L"Default", L"256 samples", L"144 samples"} && chosen() == L"144 samples" && saved() == 144,
              "Held again, the device's list and the saved length are back.");

        // Stress: 2,000 changes of output and device in turn with 32 saved. Every list is that of its device, the
        // length that plays is shown, and the saved length never moves.
        Check(pick(Output, Shared) && pick(Driver, HeadphonesRow), "The first device again, for the stress.");
        Check(pick(Buffer, 5) && lengths() == Lengths{32, 32, L"32 samples"}, "32 again, for the stress.");
        struct Stop { std::string_view combo; std::size_t row; std::uint32_t plays; std::size_t count; };
        constexpr std::array<Stop, 4> Stops{Stop{Output, Alone, 144, 3}, Stop{Driver, HeadphonesRow, 480, 1},
                                            Stop{Output, Shared, 128, 3}, Stop{Driver, HeadphonesRow, 32, 5}};
        constexpr int Changes = 2000;
        const auto begin = std::chrono::steady_clock::now();
        for (int round = 0; round < Changes; ++round)
        {
            const Stop &stop = Stops[static_cast<std::size_t>(round) % Stops.size()];
            Check(pick(stop.combo, stop.row) && backend->buffer == stop.plays && rows().size() == stop.count,
                  "Every change of output or device shows that device's list.");
            Check(saved() == 32, "No change of output or device saves a buffer.");
        }
        const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - begin;
        Check(chosen() == L"32 samples" && backend->buffer == 32, "After 2,000 changes the saved length plays on its device.");
        std::printf("Options device buffer list stress: %d changes in %.4g ms.\n", Changes, spent.count());
        panelOwner.reset();
    }

    // The game's hold of an audio device it asked for alone: kept in front, and behind another program's window only
    // while a chart runs; let go after half a second behind, taken again at once.
    void TestAudioDeviceHold()
    {
        static_assert(AudioDeviceHold::Keeps(false, false) && AudioDeviceHold::Keeps(false, true));
        static_assert(AudioDeviceHold::Keeps(true, true) && !AudioDeviceHold::Keeps(true, false));
        static_assert(AudioDeviceHold::ReleaseDelaySeconds == 0.5);
        std::string error;
        AudioSystem audio;
        Check(Done(audio.Initialize({}, &CreateBackend, &CreateClip), error), "Initialize the audio device hold fixture.");
        AudioDeviceHold hold;
        InputState input;
        // One Update of `seconds` with the window in front or behind; what the hold reports.
        const auto update = [&](const bool inBackground, const double seconds) {
            return hold.Update(UpdateContext{seconds, 0.0, 0, input, audio, std::nullopt, false, inBackground});
        };
        const auto after = [&](const bool inBackground, const double seconds) {
            for (double passed = 0.0; passed < seconds; passed += 0.01)
                Check(!update(inBackground, 0.01), "A change of hold that works reports nothing.");
        };

        // In front nothing changes, however long.
        after(false, 2.0);
        Check(backend->held && backend->holdChanges == 0, "In front the device is kept and nothing is asked of the audio system.");
        // Behind: kept for the delay, then let go once, and not asked again.
        after(true, 0.4);
        Check(backend->held && backend->holdChanges == 0, "Behind for less than the delay the device is kept.");
        after(true, 0.2);
        Check(!backend->held && backend->holdChanges == 1, "Behind for the delay the device is let go, once.");
        after(true, 3.0);
        Check(!backend->held && backend->holdChanges == 1, "Let go, nothing more is asked while the window stays behind.");
        // Back in front: taken at the first Update.
        Check(!update(false, 0.001) && backend->held && backend->holdChanges == 2, "Back in front the device is taken at once.");
        // Behind for a moment, again and again: the delay starts over each time and nothing is let go.
        for (int look = 0; look < 20; ++look)
        {
            after(true, 0.3);
            after(false, 0.05);
        }
        Check(backend->held && backend->holdChanges == 2, "A window that is behind for moments only lets go of nothing.");

        // A chart runs: behind another window the device is kept for as long as it does.
        hold.SetChartRunning(true);
        after(true, 3.0);
        Check(backend->held && backend->holdChanges == 2 && hold.ChartRunning(), "While a chart runs the device is kept behind another window.");
        // It is paused there: let go after the delay, counted from the pause.
        hold.SetChartRunning(false);
        after(true, 0.4);
        Check(backend->held, "After a pause behind another window the delay runs first.");
        after(true, 0.2);
        Check(!backend->held && backend->holdChanges == 3, "Paused behind another window, the device is let go.");
        // The chart runs again while the window is still behind (a load that ended): taken at once.
        hold.SetChartRunning(true);
        Check(!update(true, 0.001) && backend->held && backend->holdChanges == 4, "A chart that runs takes the device, behind another window too.");
        hold.SetChartRunning(false);

        // The audio system refuses: its reason is reported, and the next Update asks again.
        after(true, 0.6);
        backend->holdRefusal = "Nothing opens.";
        const auto refused = update(false, 0.001);
        Check(refused && *refused == "Nothing opens." && !backend->held, "A refused change reports the audio system's reason.");
        backend->holdRefusal.reset();
        Check(!update(false, 0.001) && backend->held, "The next Update takes the device.");

        // Stress: 20,000 Updates of a millisecond, the window behind on every other one. Nothing is let go.
        const int changes = backend->holdChanges;
        for (int frame = 0; frame < 20000; ++frame)
            static_cast<void>(update(frame % 2 == 0, 0.001));
        Check(backend->held && backend->holdChanges == changes, "A window that flickers between front and behind changes nothing.");
    }

    void TestExtraOptions(const std::filesystem::path &folder)
    {
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings(folder / "Extra.ini", assets);
        std::string error;
        Check(!settings.Load(), "Create extra options fixture.");
        AudioSystem audio;
        Check(Done(audio.Initialize({}, &CreateBackend, &CreateClip), error), "Initialize extra option audio fixture.");
        TextCatalog texts{assets};
        Visual2DCanvas canvas;
        TestWindow window;
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        std::optional<OptionsPanel> panelOwner(std::in_place, canvas, audio, texts, settings, skinSelection, theme, &window);
        auto &panel = *panelOwner;
        panel.Toggle();
        panel.Update(.2);
        Visual2DInputRouter router;
        const auto click = [&](std::string_view name)
        {
            Action action;
            action.source = FindNode(canvas.Root(), name).Id();
            action.change = Action::Clicked{};
            Check(panel.ProcessAction(action), "Option field click is consumed.");
        };
        Section(panel, canvas, "Display");
        Check(panel.ProcessAction(Select(canvas, "Options.Resolution.Combo", 1)) && window.size.width == 960 &&
                  settings.Values().windowHeight == 540,
              "Resolution applies and persists immediately.");
        // The width and height boxes under the drop-down (engine number boxes), driven as a Scene drives them: a pick
        // sets both, a typed side applies when the typing ends, and wheel or Up/Down steps wait until then.
        {
            Visual2DKeyboardRouter keyboard;
            auto &widthNode = FindNode(canvas.Root(), "Options.Resolution.Width");
            auto &heightNode = FindNode(canvas.Root(), "Options.Resolution.Height");
            const auto &width = *widthNode.GetComponent<NumberBoxComponent>();
            const auto &height = *heightNode.GetComponent<NumberBoxComponent>();
            auto &combo = Combo(canvas, "Options.Resolution.Combo");
            const auto expect = [](const bool value, const char *message) { Check(value, message); };
            const auto at = [&](Visual2DNode &node) {
                Reveal(canvas, node);
                return Centre(node);
            };
            const auto drive = [&](const Point point, const bool down, const bool changed,
                                   const std::vector<TextInputEvent> &typed = {}) {
                Drive(panel, canvas, router, keyboard, point, down, changed, typed);
            };
            const auto clickOn = [&](Visual2DNode &node) {
                const Point point = at(node);
                drive(point, true, true);
                drive(point, false, true);
            };
            const auto key = [&](Visual2DNode &node, const std::uint16_t virtualKey) {
                drive(at(node), false, false, {{TextInputEvent::EditKey{virtualKey, false, false, false}}});
            };
            const auto keys = [&](Visual2DNode &node, const std::uint16_t virtualKey, const int count) {
                for (int repeat = 0; repeat < count; ++repeat)
                    key(node, virtualKey);
            };
            // Clicks the box, replaces its text and presses last (Enter or Escape).
            const auto typeInto = [&](Visual2DNode &node, const std::wstring_view text, const std::uint16_t last) {
                clickOn(node);
                std::vector<TextInputEvent> events{{TextInputEvent::EditKey{'A', true, false, false}},
                                                   {TextInputEvent::EditKey{VK_DELETE, false, false, false}}};
                for (const wchar_t character : text)
                    events.push_back({TextInputEvent::Character{static_cast<char32_t>(character)}});
                events.push_back({TextInputEvent::EditKey{last, false, false, false}});
                drive(at(node), false, false, events);
            };
            const auto saved = [&] {
                return WindowResolution{settings.Values().windowWidth, settings.Values().windowHeight};
            };
            const auto shows = [&](const double shownWidth, const double shownHeight) {
                return width.Value() == shownWidth && height.Value() == shownHeight;
            };
            const auto pick = [&](const std::size_t index) {
                Check(panel.ProcessAction(Select(canvas, "Options.Resolution.Combo", index)),
                      "A resolution is picked.");
            };
            expect(shows(960, 540), "The boxes show the window's size.");
            expect(width.Range().minimum == 256 && width.Range().maximum == 1920,
                   "Width goes from 256 to the monitor's.");
            expect(height.Range().minimum == 144 && height.Range().maximum == 1080,
                   "Height goes from 144 to the monitor's.");
            pick(0);
            expect(window.size == WindowResolution{1280, 720} && shows(1280, 720), "A pick sets both boxes.");
            pick(1);
            expect(shows(960, 540) && combo.Items().size() == 2, "A listed size adds no Custom item.");

            typeInto(widthNode, L"1000", VK_RETURN);
            expect(window.size == WindowResolution{1000, 540} && saved() == window.size,
                   "Enter applies the typed width with the window's height and saves the size.");
            expect(combo.Items().size() == 3 && combo.SelectedIndex() == 2, "A size not in the list is the last item.");
            expect(combo.Items()[2] == L"Custom (1000 × 540)" && !panel.OwnsKeyboard(),
                   "The drop-down shows it as Custom and the typing has ended.");
            pick(0);
            expect(window.size == WindowResolution{1280, 720} && combo.Items().size() == 2,
                   "Picking a listed size after Custom drops the Custom item.");
            expect(combo.SelectedIndex() == 0 && shows(1280, 720), "The picked size stays selected.");
            pick(1);
            typeInto(heightNode, L"2000", VK_RETURN);
            expect(window.size == WindowResolution{960, 1080} && shows(960, 1080),
                   "A height past the monitor is kept at the monitor's.");
            typeInto(widthNode, L"100", VK_RETURN);
            expect(window.size == WindowResolution{256, 1080} && saved() == window.size, "A width under 256 is 256.");
            typeInto(widthNode, L"700", VK_ESCAPE);
            expect(window.size.width == 256 && width.Value() == 256, "Escape drops the typed width.");
            clickOn(widthNode);
            key(widthNode, VK_DOWN);
            key(widthNode, VK_RETURN);
            expect(window.size.width == 256 && width.Value() == 256, "Down stops at 256.");

            // Steps wait while the box keeps the keyboard and apply once when the typing ends.
            int resizes = window.resizes;
            clickOn(widthNode);
            keys(widthNode, VK_UP, 3);
            expect(width.Value() == 259 && window.size.width == 256, "Up steps the width box and waits.");
            expect(window.resizes == resizes && saved().width == 256, "A waiting step neither resizes nor saves.");
            clickOn(FindNode(canvas.Root(), "Options.Resolution.Label"));
            expect(window.size.width == 259 && saved().width == 259, "A press elsewhere applies the steps.");
            expect(window.resizes == resizes + 1 && !panel.OwnsKeyboard(), "The steps apply in one resize.");
            clickOn(widthNode);
            key(widthNode, VK_DOWN);
            clickOn(heightNode);
            expect(window.size.width == 258 && height.IsEditing(),
                   "Taking the height box applies the width's step first.");
            key(heightNode, VK_DOWN);
            key(heightNode, VK_RETURN);
            expect(window.size == WindowResolution{258, 1079} && saved() == window.size,
                   "Enter applies the height's step.");
            // Escape drops only typed text: the steps stay and apply as the typing ends.
            clickOn(widthNode);
            keys(widthNode, VK_UP, 3);
            key(widthNode, VK_ESCAPE);
            expect(window.size.width == 261 && saved().width == 261, "Escape after steps applies the steps.");
            // A pick replaces both sides: a waiting step is dropped and the window resizes once.
            resizes = window.resizes;
            clickOn(widthNode);
            key(widthNode, VK_UP);
            pick(1);
            expect(window.size == WindowResolution{960, 540} && window.resizes == resizes + 1,
                   "A pick drops a waiting step and resizes once.");
            expect(shows(960, 540) && !panel.OwnsKeyboard(), "After a pick the boxes show it and nothing types.");
            // Another refresh while a step waits keeps the step shown, and it applies when the typing ends. (The frame
            // after the pick, the box gives the keyboard up, before the next press.)
            drive(at(widthNode), false, false);
            clickOn(widthNode);
            key(widthNode, VK_UP);
            panel.RefreshTexts();
            expect(width.Value() == 961 && window.size.width == 960, "A refresh keeps a waiting step shown.");
            key(widthNode, VK_RETURN);
            expect(window.size.width == 961 && saved().width == 961, "The shown step applies when the typing ends.");

            window.reject = true;
            typeInto(widthNode, L"800", VK_RETURN);
            window.reject = false;
            expect(window.size.width == 961 && saved().width == 961,
                   "A refused resize keeps the size and the saved one.");
            expect(width.Value() == 961, "A refused resize shows the window's width again.");
            // Windows keeps a window under its largest size: the size saved and shown is the one the window took.
            window.largest = WindowResolution{1500, 1000};
            typeInto(widthNode, L"1800", VK_RETURN);
            window.largest.reset();
            expect(window.size.width == 1500 && saved().width == 1500, "The saved width is the one the window took.");
            expect(width.Value() == 1500, "The box shows the width the window took.");
            // A window larger than its monitor (moved from a larger one) shows its own size; a height keeps that width.
            window.size = WindowResolution{2560, 1440};
            panel.RefreshTexts();
            expect(shows(2560, 1440) && width.Range().maximum == 2560,
                   "A window larger than its monitor shows its size.");
            typeInto(heightNode, L"1000", VK_RETURN);
            expect(window.size == WindowResolution{2560, 1000} && saved() == window.size,
                   "A height on a window wider than its monitor keeps its width.");
            pick(1);

            // Held Up repeats a key a frame: 300 repeats resize nothing until the typing ends, then once.
            {
                constexpr int Repeats = 300;
                resizes = window.resizes;
                clickOn(widthNode);
                const auto began = std::chrono::steady_clock::now();
                keys(widthNode, VK_UP, Repeats);
                const auto spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began);
                expect(width.Value() == 960 + Repeats && window.resizes == resizes,
                       "Held Up steps and resizes nothing yet.");
                key(widthNode, VK_RETURN);
                expect(window.size.width == 960 + Repeats && window.resizes == resizes + 1,
                       "The held steps apply once.");
                std::cout << "Options resolution stress: " << Repeats << " held Up repeats in " << spent.count()
                          << " ms." << std::endl;
                clickOn(widthNode);
                keys(widthNode, VK_UP, 2000);
                expect(width.Value() == 1920, "Steps stop at the monitor's width.");
                key(widthNode, VK_RETURN);
                expect(window.size.width == 1920 && combo.Items()[combo.SelectedIndex()] == L"Custom (1920 × 540)",
                       "The width at the monitor's applies as a Custom size.");
            }

            // A drag: a pixel per Canvas unit from the width at the press, applied once on the release.
            pick(1);
            resizes = window.resizes;
            const Point centre = at(widthNode);
            drive(centre, true, true);
            drive({centre.x + 15, centre.y}, true, false);
            drive({centre.x + 30, centre.y}, true, false);
            const bool waited = width.Value() == 990 && window.size.width == 960;
            drive({centre.x + 30, centre.y}, false, true);
            expect(waited && window.size.width == 990, "A drag shows the width and applies it on the release.");
            expect(window.resizes == resizes + 1 && !panel.OwnsKeyboard(), "A drag resizes once and leaves no typing.");
            pick(1);

            // Keys the drawer routes (KeyPress) while a box types are the box's: no position number takes them.
            {
                const auto placement = window.placement;
                const auto position = settings.Values().windowPosition;
                clickOn(widthNode);
                expect(panel.HandleKey('7', router) && panel.HandleKey(VK_RETURN, router),
                       "The typing box holds the keys.");
                expect(window.placement == placement && settings.Values().windowPosition == position,
                       "Keys meant for a box move no window.");
                key(widthNode, VK_ESCAPE);
            }
            // Closing the drawer applies a waiting step; the drawer opens again for the checks after these.
            clickOn(widthNode);
            key(widthNode, VK_UP);
            panel.Toggle();
            expect(window.size.width == 961 && saved().width == 961, "Closing the drawer applies a waiting step.");
            drive(centre, false, false);
            panel.Toggle();
            panel.Update(.2);
            Section(panel, canvas, "Display");
            pick(1);
            expect(window.size == WindowResolution{960, 540} && saved() == window.size,
                   "The window is back at 960x540.");
        }
        Check(!FindNode(canvas.Root(), "Options.Position.X").IsEnabled() &&
                  !FindNode(canvas.Root(), "Options.Position.Center").IsEnabled(),
              "A framed window is not moved from the options.");
        window.reject = true;
        Check(panel.ProcessAction(Select(canvas, "Options.Resolution.Combo", 0)) &&
                  settings.Values().windowWidth == 960,
              "Native resize failure preserves saved size.");
        Check(panel.ProcessAction(Select(canvas, "Options.WindowMode.Combo", 1)) &&
                  window.mode == WindowMode::Windowed && settings.Values().windowMode == WindowMode::Windowed,
              "Native window mode failure preserves the saved mode.");
        window.reject = false;
        Check(panel.ProcessAction(Select(canvas, "Options.WindowMode.Combo", 1)) &&
                  window.mode == WindowMode::Borderless && settings.Values().windowMode == WindowMode::Borderless,
              "The window mode applies and persists immediately.");
        Check(ui_kit::DropdownOf(FindNode(canvas.Root(), "Options.WindowMode.Combo")).SelectedIndex() == 1 &&
                  window.size.width == 960,
              "The borderless choice is shown and keeps the resolution.");
        // A monitor Windows cannot describe: its reason is shown and the list keeps only the window's size.
        window.listFailure = "Injected monitor failure";
        Check(panel.ProcessAction(Select(canvas, "Options.WindowMode.Combo", 1)), "The display controls refresh.");
        Check(Combo(canvas, "Options.Resolution.Combo").Items().size() == 1 &&
                  FindNode(canvas.Root(), "Options.Status").GetComponent<TextVisualComponent>()->Text().find(
                      L"Injected monitor failure") != std::wstring_view::npos,
              "A failed monitor query shows its reason and lists only the window's size.");
        window.listFailure.reset();
        Check(panel.ProcessAction(Select(canvas, "Options.WindowMode.Combo", 1)) &&
                  Combo(canvas, "Options.Resolution.Combo").Items().size() == 2,
              "The list comes back once Windows describes the monitor.");
        // Alt+wheel changes the volumes alone (OptionSettings::VolumeRevision): 1,000 notches (timed, printed) refresh only
        // the volume rows, never the whole drawer or the monitor's list; another option refreshes it all as before.
        {
            auto &musicTrack = FindNode(canvas.Root(), "Options.Volume.Music");
            const auto keptVolumes = settings.Values().volumes;
            panel.Update(0); // Shows what the steps above saved.
            const auto refreshes = panel.FullRefreshes();
            const int listings = window.listings;
            constexpr int Notches = 1000;
            bool followed = true;
            const auto began = std::chrono::steady_clock::now();
            for (int notch = 0; notch < Notches; ++notch)
            {
                // What VolumeOverlay does for one notch over the music meter.
                auto candidate = settings.Values();
                candidate.volumes = StepVolume(candidate.volumes, VolumeTarget::Music, notch % 3 == 0 ? 1 : -1);
                if (candidate.volumes != settings.Values().volumes)
                    static_cast<void>(settings.Save(candidate));
                panel.Update(0);
                const auto shown = std::to_wstring(settings.Values().volumes.music) + L"%";
                followed = followed && SliderText(musicTrack) == shown;
            }
            const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - began;
            std::cout << "perf: " << Notches << " volume notches with the drawer: " << spent.count() << " ms, "
                      << panel.FullRefreshes() - refreshes << " whole refreshes, " << window.listings - listings
                      << " monitor queries" << std::endl;
            Check(followed, "The music volume row follows every notch.");
            Check(panel.FullRefreshes() == refreshes && window.listings == listings,
                  "1,000 notches refresh neither the whole drawer nor the monitor's list.");
            auto other = settings.Values();
            other.keyBeamOpacity = other.keyBeamOpacity == 100 ? 90 : 100;
            other.volumes = keptVolumes;
            Check(!settings.Save(other), "Another option is taken.");
            panel.Update(0);
            Check(panel.FullRefreshes() == refreshes + 1 && window.listings > listings,
                  "Another option refreshes the whole drawer, the monitor's list included, as before.");
        }
        // Screen position: a Borderless 960x540 picture on the 1920x1080 test monitor.
        auto &positionX = FindNode(canvas.Root(), "Options.Position.X");
        auto &positionY = FindNode(canvas.Root(), "Options.Position.Y");
        const auto fieldText = [](Visual2DNode &node) { return node.GetComponent<TextVisualComponent>()->Text(); };
        Check(positionX.IsEnabled() && fieldText(positionX) == L"480" && fieldText(positionY) == L"270",
              "A borderless picture starts centred and can be moved.");
        click("Options.Position.X");
        Check(panel.OwnsKeyboard(), "The X field captures numeric input.");
        for (const auto key : {'1', '0', '0'})
            Check(panel.HandleKey(static_cast<std::uint16_t>(key), router), "Capture position digit.");
        Check(panel.HandleKey(VK_RETURN, router) && window.Position() == WindowPosition{100, 270} &&
                  settings.Values().windowPosition == WindowPosition{100, 270},
              "Enter moves the picture and saves the position.");
        Check(!panel.OwnsKeyboard(), "An applied position ends the numeric input.");
        click("Options.Position.Y");
        for (const auto key : {'9', '9', '9', '9'})
            Check(panel.HandleKey(static_cast<std::uint16_t>(key), router), "Capture position digit.");
        Check(panel.HandleKey(VK_RETURN, router) && settings.Values().windowPosition == WindowPosition{100, 540} &&
                  fieldText(positionY) == L"540",
              "A position off the monitor is brought back and the corrected value is saved.");
        // The monitor is drawn 120 units tall for its 1080 pixels; +Y is up on the Canvas.
        auto &picture = FindNode(canvas.Root(), "Options.Position.Picture");
        const auto pictureBounds = picture.BoundsInCanvas();
        const float unitsPerPixel = 120.0F / 1080.0F;
        const Point grab{pictureBounds.x + pictureBounds.width / 2, pictureBounds.y + pictureBounds.height / 2};
        const Point dropped{grab.x + 180 * unitsPerPixel, grab.y + 90 * unitsPerPixel};
        InputState dragInput;
        InputStateTestAccess::Press(dragInput);
        Check(panel.ProcessInput(dragInput, grab, picture.Id(), router), "Pressing the picture starts a drag.");
        InputStateTestAccess::Hold(dragInput);
        Check(panel.ProcessInput(dragInput, dropped, picture.Id(), router) &&
                  window.Position() == WindowPosition{100, 540} && fieldText(positionX) == L"280",
              "A drag shows its position and leaves the window in place until the release.");
        InputStateTestAccess::Release(dragInput);
        static_cast<void>(panel.ProcessInput(dragInput, dropped, {}, router));
        Check(window.Position() == WindowPosition{280, 450} &&
                  settings.Values().windowPosition == WindowPosition{280, 450},
              "Releasing the picture moves the window once and saves the position.");
        // Fast drags far past the monitor, and drags the closing drawer cuts short: the picture stays on the monitor,
        // the window moves once per release, and a cut drag moves nothing.
        {
            InputState input; // One for every frame: a held button stays down from its press.
            const auto drive = [&](void (*set)(InputState &), const Point at, const NodeId over) {
                set(input);
                static_cast<void>(panel.ProcessInput(input, at, over, router));
            };
            constexpr int Drags = 500;
            const int moves = window.moves;
            int released = 0;
            bool held = true;
            for (int count = 0; count < Drags; ++count)
            {
                const auto bounds = picture.BoundsInCanvas();
                const Point start{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
                const float side = count % 2 == 0 ? 1.0F : -1.0F;
                const WindowPosition stood = window.Position();
                drive(InputStateTestAccess::Press, start, picture.Id());
                for (int step = 1; step <= 4; ++step)
                {
                    const float distance = side * static_cast<float>(step);
                    drive(InputStateTestAccess::Hold, {start.x + distance * 60, start.y - distance * 40}, {});
                }
                const WindowPosition corner = side > 0 ? WindowPosition{960, 540} : WindowPosition{0, 0};
                held = held && fieldText(positionX) == std::to_wstring(corner.x) &&
                       fieldText(positionY) == std::to_wstring(corner.y);
                if (count % 50 == 49)
                {
                    panel.Toggle();
                    drive(InputStateTestAccess::Release, start, {});
                    held = held && window.Position() == stood;
                    panel.Toggle();
                    panel.Update(.2);
                    Section(panel, canvas, "Display");
                    continue;
                }
                drive(InputStateTestAccess::Release, {start.x + side * 240, start.y - side * 160}, {});
                held = held && window.Position() == corner && settings.Values().windowPosition == corner;
                released += stood == corner ? 0 : 1;
            }
            Check(held, "Fast drags stop at the monitor's edges and a cut drag moves nothing.");
            Check(window.moves == moves + released, "The window moves once per drag that changed its place.");
        }
        click("Options.Position.Center");
        Check(window.Position() == WindowPosition{480, 270} && !settings.Values().windowPosition.has_value(),
              "Center returns the picture to the middle and removes the saved position.");
        click("Options.Position.X");
        for (const auto key : {'1', '0', '0'})
            Check(panel.HandleKey(static_cast<std::uint16_t>(key), router), "Capture position digit.");
        Check(panel.HandleKey(VK_RETURN, router) && settings.Values().windowPosition == WindowPosition{100, 270},
              "The position is saved again once the file is writable.");
        Check(ui_kit::DropdownOf(FindNode(canvas.Root(), "Options.Notation.Combo")).SelectedIndex() == 0,
              "Song texts start in their first notation.");
        Check(panel.ProcessAction(Select(canvas, "Options.Notation.Combo", 1)) &&
                  settings.Values().notation == TextNotation::Romanized &&
                  ui_kit::DropdownOf(FindNode(canvas.Root(), "Options.Notation.Combo")).SelectedIndex() == 1,
              "The notation choice is saved at once.");
        // Skins: one whose folder went while the list showed it is not taken and not saved; one that is there is both.
        {
            const auto skins = assets.UserAssetRoot() / "Skins";
            // The runner's asset root is the checkout's own: its choices are put back whatever happens here.
            const KeptFile choicesFile{skins / "skin.ini"};
            const auto place = [&skins](const std::wstring &name) {
                std::filesystem::create_directories(skins / name);
                std::ofstream(skins / name / "skin.ini") << "[Folders]\n";
            };
            place(L"Options Gone");
            place(L"Options Kept");
            panel.Toggle();
            panel.Toggle();
            panel.Update(.2);
            Section(panel, canvas, "Visual");
            const auto names = skinSelection.AvailableNames();
            const auto choose = [&](const std::wstring_view name) {
                const auto found = std::ranges::find(names, name);
                Check(found != names.end(), "The list has the test's skins.");
                return panel.ProcessAction(
                    Select(canvas, "Options.Skin.Combo", static_cast<std::size_t>(found - names.begin())));
            };
            const auto shown = [&] {
                return names.at(ui_kit::DropdownOf(FindNode(canvas.Root(), "Options.Skin.Combo")).SelectedIndex());
            };
            const auto saved = [&] {
                SkinChoiceFile file{skins / "skin.ini"};
                Check(!file.Load(), "The skin choices can be read.");
                return file.Choices().contains("All") ? file.Choices().at("All") : std::wstring{};
            };
            const auto isUsed = [&](const std::wstring_view name) {
                return skinSelection.CurrentName() == name && saved() == name && shown() == name;
            };
            Check(choose(L"Options Kept") && isUsed(L"Options Kept"), "A chosen skin is used and saved.");
            std::filesystem::remove_all(skins / L"Options Gone");
            Check(choose(L"Options Gone") && isUsed(L"Options Kept"),
                  "A skin whose folder is gone changes nothing, in use, saved or shown.");
            Check(choose(L"Default Skin") && isUsed(L"Default Skin"), "Back to the Default Skin.");
            std::filesystem::remove_all(skins / L"Options Kept");
        }
        // The frame limit is a row of three tabs (1x, 2x, Unlimited), clicked as a Scene routes the pointer: a new
        // install starts at 2x and a click saves at once.
        {
            Visual2DKeyboardRouter keyboard;
            auto &rateNode = FindNode(canvas.Root(), "Options.RenderRate.Tabs");
            auto &rates = ui_kit::TabsOf(rateNode);
            const auto clickTab = [&](const std::size_t index) {
                Visual2DNode *tab = rates.TabNode(index);
                Check(tab != nullptr, "Every frame limit tab has a node.");
                if (tab == nullptr)
                    return;
                Reveal(canvas, *tab);
                Drive(panel, canvas, router, keyboard, Centre(*tab), true, true);
                Drive(panel, canvas, router, keyboard, Centre(*tab), false, true);
            };
            const auto shows = [&](const RenderRateMode mode, const std::size_t tab) {
                return settings.Values().renderRate == mode && rates.Chosen() == tab;
            };
            canvas.Update(0);
            Check(rates.Tabs().size() == 3 && shows(RenderRateMode::DisplayDouble, 1),
                  "A new install renders at twice the display refresh rate, with the 2x tab chosen.");
            Check(rates.Tabs()[0].width == rates.Tabs()[2].width &&
                      rates.Tabs()[0].width * 3 + rates.Style().gap * 2 == rateNode.NodeSize().width,
                  "The three tabs share the field width equally.");
            clickTab(2);
            Check(shows(RenderRateMode::Unlimited, 2), "The frame limit choice is saved at once.");
            // A click refreshes the shown tab without building the tabs again (the clicked node and its hover stay).
            const auto nodeOf = [&](const std::size_t index) {
                const Visual2DNode *tab = rates.TabNode(index);
                return tab != nullptr ? std::optional{tab->Id()} : std::nullopt;
            };
            const auto before = nodeOf(0);
            clickTab(0);
            Check(shows(RenderRateMode::Display, 0), "The frame limit can be the refresh rate.");
            Check(before.has_value() && nodeOf(0) == before, "A click keeps the tab nodes; only new labels rebuild them.");
            clickTab(0);
            Check(shows(RenderRateMode::Display, 0), "A click on the chosen tab changes nothing.");
            clickTab(1);
            Check(shows(RenderRateMode::DisplayDouble, 1), "The frame limit can be twice the refresh rate.");
            // Quick clicks through the tabs: each takes the value once and the shown tab follows the taken value.
            {
                constexpr int Clicks = 300;
                const auto began = std::chrono::steady_clock::now();
                for (int repeat = 0; repeat < Clicks; ++repeat)
                    clickTab(static_cast<std::size_t>(repeat % 3));
                const auto spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began);
                Check(shows(RenderRateMode::Unlimited, 2) && rates.Tabs().size() == 3,
                      "Quick tab clicks end on the last one clicked.");
                std::cout << "Options frame limit stress: " << Clicks << " tab clicks in " << spent.count() << " ms."
                          << std::endl;
                clickTab(1);
            }
            panel.RefreshTexts();
            canvas.Update(0);
            const auto labels = rates.Tabs() | std::views::transform(&Tab::label);
            Check(std::ranges::equal(labels, std::array<std::wstring_view, 3>{L"1x", L"2x", L"Unlimited"}) &&
                      shows(RenderRateMode::DisplayDouble, 1),
                  "The tabs read 1x, 2x and Unlimited, and a text refresh keeps the chosen one.");
        }
        // What a shown chart difficulty is: its number, its goal and its type.
        Section(panel, canvas, "Visual");
        const auto difficulty = [&](const std::string &name) -> const auto & { return ui_kit::DropdownOf(FindNode(canvas.Root(), "Options." + name + ".Combo")); };
        Check(settings.Values().difficultyScale == DifficultyScale::Level && difficulty("DifficultyScale").SelectedIndex() == 0,
              "Difficulties start as levels.");
        Check(settings.Values().difficultyGoal == DifficultyGoal::Accuracy96 && difficulty("DifficultyGoal").SelectedIndex() == 3,
              "Difficulties start for 96%.");
        for (std::size_t choice = DifficultyGoalChoices.size(); choice-- > 0;)
            Check(panel.ProcessAction(Select(canvas, "Options.DifficultyGoal.Combo", choice)) &&
                      settings.Values().difficultyGoal == DifficultyGoalChoices[choice].value &&
                      difficulty("DifficultyGoal").SelectedIndex() == choice,
                  "Choosing a goal saves it and shows it.");
        Check(panel.ProcessAction(Select(canvas, "Options.DifficultyScale.Combo", 1)) &&
                  settings.Values().difficultyScale == DifficultyScale::Stars && difficulty("DifficultyScale").SelectedIndex() == 1,
              "Choosing the star scale saves it and shows it.");
        const auto &types = difficulty("DifficultyType");
        Check(settings.Values().difficultyType == DifficultyType::Total && types.SelectedIndex() == 0 &&
                  types.Items() == std::vector<std::wstring>{L"Total", L"Physical"},
              "Difficulties start as totals, in a list of Total and Physical.");
        for (const std::size_t choice : {1U, 0U, 1U})
            Check(panel.ProcessAction(Select(canvas, "Options.DifficultyType.Combo", choice)) &&
                      settings.Values().difficultyType == DifficultyTypeChoices[choice].value && types.SelectedIndex() == choice,
                  "Choosing a type saves it and shows it.");
        Section(panel, canvas, "Audio");
        // How music is loaded: whole as before, until the player chooses the double buffer; saved at once, both ways.
        const auto loadings = [&]() -> const auto & { return ui_kit::DropdownOf(FindNode(canvas.Root(), "Options.MusicLoading.Combo")); };
        Check(settings.Values().musicLoading == MusicLoading::WholeFile && loadings().SelectedIndex() == 0 &&
                  loadings().Items().size() == MusicLoadingChoices.size(),
              "Music starts loaded whole.");
        for (const std::size_t choice : {1U, 0U, 1U})
            Check(panel.ProcessAction(Select(canvas, "Options.MusicLoading.Combo", choice)) &&
                      settings.Values().musicLoading == MusicLoadingChoices[choice].value &&
                      loadings().SelectedIndex() == choice,
                  "Choosing how music is loaded saves it and shows it.");
        // The audio buffer plays and is saved at once.
        backend->lengths = AudioBufferLengths{480, 32, 480, 16};
        backend->buffer = 480;
        panel.RefreshTexts();
        const auto bufferList = [&]() -> const auto & { return ui_kit::DropdownOf(FindNode(canvas.Root(), "Options.Buffer.Combo")); };
        Check(settings.Values().audioBufferLength == AudioOwnDspBufferLength && bufferList().SelectedIndex() == 0,
              "The audio buffer starts at the device's own.");
        constexpr std::array<std::uint32_t, 5> Offered{AudioOwnDspBufferLength, 256, 128, 64, 32};
        for (const std::size_t choice : {1U, 3U, 4U, 0U, 2U})
        {
            Check(panel.ProcessAction(Select(canvas, "Options.Buffer.Combo", choice)) && backend->asked == Offered[choice],
                  "Choosing an audio buffer plays it.");
            Check(settings.Values().audioBufferLength == Offered[choice] && bufferList().SelectedIndex() == choice,
                  "The chosen buffer is saved and shown.");
        }
        {
            // Each text lands in its own field: buffer items read samples, the outputs keep their names.
            const auto &buffers = ui_kit::DropdownOf(FindNode(canvas.Root(), "Options.Buffer.Combo")).Items();
            const auto &outputs = ui_kit::DropdownOf(FindNode(canvas.Root(), "Options.Output.Combo")).Items();
            Check(buffers.size() == 5 && buffers[1].starts_with(L"256 ") && buffers[1].find(L"WASAPI") == std::wstring::npos,
                  "Buffer items read the sample count and its unit.");
            Check(buffers[3].starts_with(L"64 ") && buffers[4].starts_with(L"32 "), "The list ends at 64 and 32 samples.");
            Check(std::ranges::find(outputs, std::wstring(L"WASAPI")) != outputs.end() &&
                      std::ranges::find(outputs, std::wstring(L"WASAPI Exclusive")) != outputs.end(),
                  "Output names stay WASAPI and WASAPI Exclusive.");
            // Every backend reads its own caption: none empty, none shared.
            const std::set<std::wstring> distinct(outputs.begin(), outputs.end());
            Check(distinct.size() == outputs.size() && !distinct.contains(L""), "Each output backend has its own caption.");
        }
        // The offset is the engine's number box, driven as a Scene drives it: a click types into it, Enter saves
        // and ends the typing, Escape puts the saved value back, and a sideways drag changes it.
        {
            Visual2DKeyboardRouter keyboard;
            auto &offsetNode = FindNode(canvas.Root(), "Options.Offset.Input");
            const auto &offset = *offsetNode.GetComponent<NumberBoxComponent>();
            Reveal(canvas, offsetNode);
            const Point centre = Centre(offsetNode);
            const auto drive = [&](const Point at, const bool down, const bool changed,
                                   const std::vector<TextInputEvent> &typed = {}) {
                Drive(panel, canvas, router, keyboard, at, down, changed, typed);
            };
            const auto clickAt = [&](const Point at) {
                drive(at, true, true);
                drive(at, false, true);
            };
            // Replaces the whole text, then presses the given key (Enter or Escape) if any.
            const auto typeLine = [&](const std::wstring_view text, const std::optional<std::uint16_t> last) {
                std::vector<TextInputEvent> events{{TextInputEvent::EditKey{'A', true, false, false}},
                                                   {TextInputEvent::EditKey{VK_DELETE, false, false, false}}};
                for (const wchar_t character : text)
                    events.push_back({TextInputEvent::Character{static_cast<char32_t>(character)}});
                if (last)
                    events.push_back({TextInputEvent::EditKey{*last, false, false, false}});
                drive(centre, false, false, events);
            };
            const auto offsetMs = [&] { return settings.Values().globalOffsetMs; };
            clickAt(centre);
            Check(panel.OwnsKeyboard() && offset.IsEditing(), "A click on the offset field types into it.");
            typeLine(L"100", VK_RETURN);
            Check(offsetMs() == 100 && !panel.OwnsKeyboard() && offset.Text() == L"100",
                  "Enter saves integer milliseconds and ends the typing.");
            clickAt(centre);
            typeLine(L"-5", VK_RETURN);
            Check(offsetMs() == -5, "Negative offsets persist.");
            for (const std::wstring_view refused : {L"", L"--3", L"-"})
            {
                clickAt(centre);
                typeLine(refused, VK_RETURN);
                Check(offsetMs() == -5 && offset.Text() == L"-5" && !panel.OwnsKeyboard(),
                      "A text that is no number is refused: the saved offset comes back in the box.");
            }
            clickAt(centre);
            typeLine(L"1.5", VK_RETURN);
            Check(offsetMs() == 2, "A whole-number box rounds a typed 1.5 to 2.");
            clickAt(centre);
            typeLine(L"-5", VK_RETURN);
            for (const std::wstring_view end : {L"2147483647", L"-2147483648"})
            {
                clickAt(centre);
                typeLine(end, VK_RETURN);
                Check(std::to_wstring(offsetMs()) == end, "The ends of int32 are offsets.");
            }
            const std::array<std::pair<std::wstring_view, std::int32_t>, 2> pastEnds{
                {{L"2147483648", std::numeric_limits<std::int32_t>::max()},
                 {L"-2147483649", std::numeric_limits<std::int32_t>::min()}}};
            for (const auto &[typed, kept] : pastEnds)
            {
                clickAt(centre);
                typeLine(typed, VK_RETURN);
                Check(offsetMs() == kept, "A number past int32 is kept at its end.");
            }
            clickAt(centre);
            typeLine(L"-5", VK_RETURN);
            clickAt(centre);
            typeLine(L"77", VK_ESCAPE);
            Check(offsetMs() == -5 && offset.Text() == L"-5" && !panel.OwnsKeyboard(),
                  "Escape drops the typed offset and ends the typing.");
            // While typing, Up and Down step a millisecond; the step is saved once the box gives the keyboard up.
            clickAt(centre);
            drive(centre, false, false, {{TextInputEvent::EditKey{VK_UP, false, false, false}}});
            Check(offset.Value() == -4 && offsetMs() == -5 && panel.OwnsKeyboard(),
                  "Up adds a millisecond and waits while the box keeps the keyboard.");
            typeLine(L"-4", VK_RETURN);
            Check(offsetMs() == -4 && !panel.OwnsKeyboard(), "Ending the typing saves the step.");
            clickAt(centre);
            drive(centre, false, false, {{TextInputEvent::EditKey{VK_DOWN, false, false, false}}});
            clickAt(Centre(FindNode(canvas.Root(), "Options.Offset.Label")));
            Check(offsetMs() == -5, "Down's step is saved when a press elsewhere ends the typing.");
            clickAt(centre);
            // Held Up repeats a key a frame: the steps wait while the box keeps the keyboard, so 300 repeats cost no
            // more than the same frames with keys that change nothing, and the end saves them once.
            {
                constexpr int Repeats = 300;
                // The same frames with a key that saves nothing (the caret moves), to tell the saves' share.
                const auto quiet = std::chrono::steady_clock::now();
                for (int repeat = 0; repeat < Repeats; ++repeat)
                    drive(centre, false, false, {{TextInputEvent::EditKey{VK_LEFT, false, false, false}}});
                const auto baseline = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - quiet);
                const auto began = std::chrono::steady_clock::now();
                for (int repeat = 0; repeat < Repeats; ++repeat)
                    drive(centre, false, false, {{TextInputEvent::EditKey{VK_UP, false, false, false}}});
                const auto spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began);
                Check(offset.Value() == -5 + Repeats && offsetMs() == -5,
                      "Held Up steps the box and saves nothing yet.");
                typeLine(std::to_wstring(-5 + Repeats), VK_RETURN);
                Check(!settings.WriteFile(), "The exit writes the options.");
                OptionSettings reread(settings.Path(), assets);
                Check(!reread.Load() && reread.Values().globalOffsetMs == -5 + Repeats,
                      "Ending the typing saves the held steps once.");
                std::cout << "Options offset stress: " << Repeats << " held Up repeats in " << spent.count()
                          << " ms; the same frames with the caret keys " << baseline.count() << " ms." << std::endl;
                clickAt(centre);
                for (int repeat = 0; repeat < Repeats; ++repeat)
                    drive(centre, false, false, {{TextInputEvent::EditKey{VK_DOWN, false, false, false}}});
                typeLine(L"-5", VK_RETURN);
                Check(offsetMs() == -5, "Held Down takes them back.");
                clickAt(centre);
            }
            typeLine(L"", VK_ESCAPE);
            // A drag: 1 ms per pixel from the value at the press, saved once on the release.
            const auto drag = [&](const float dx) {
                const auto before = offsetMs();
                drive(centre, true, true);
                drive({centre.x + dx / 2, centre.y}, true, false);
                drive({centre.x + dx, centre.y}, true, false);
                const std::wstring shown(offset.Text());
                const bool unsaved = offsetMs() == before;
                drive({centre.x + dx, centre.y}, false, true);
                Check(unsaved, "A drag shows its offset and saves nothing until the release.");
                return shown;
            };
            Check(drag(30) == L"25" && offsetMs() == 25 && !panel.OwnsKeyboard(),
                  "Dragging right adds a millisecond per pixel, saves on release and leaves no typing behind.");
            Check(drag(-40) == L"-15" && offsetMs() == -15, "Dragging left lowers the offset from the shown one.");
            clickAt(centre);
            typeLine(L"-5", VK_RETURN);
            drive(centre, true, true);
            drive({centre.x + 3, centre.y}, true, false);
            drive({centre.x + 3, centre.y}, false, true);
            Check(offsetMs() == -5 && panel.OwnsKeyboard(), "A press that hardly moves is a click: it starts typing.");
            // A press elsewhere (the field's label) ends the typing; an unfinished invalid draft leaves the saved offset.
            typeLine(L"-", std::nullopt);
            clickAt(Centre(FindNode(canvas.Root(), "Options.Offset.Label")));
            Check(offsetMs() == -5 && offset.Text() == L"-5", "Leaving an invalid draft keeps the saved offset.");

            // Where the field is now, in view (a position edit scrolls the body to its own field).
            const auto here = [&] {
                Reveal(canvas, offsetNode);
                return Centre(offsetNode);
            };
            // One keyboard edit at a time. The offset field taking the focus ends a position number being typed...
            const auto savedPosition = settings.Values().windowPosition;
            click("Options.Position.X");
            Check(panel.OwnsKeyboard() && !offset.IsEditing(), "The X field types a position.");
            clickAt(here());
            Check(offset.IsEditing(), "A click on the offset field takes the focus.");
            Check(panel.HandleKey('7', router) && panel.HandleKey(VK_RETURN, router), "Keys go to the focused field.");
            Check(settings.Values().windowPosition == savedPosition && fieldText(positionX) != L"7",
                  "The position number being typed ended: its keys no longer reach it.");
            typeLine(L"", VK_ESCAPE);
            // ...and a position edit starting makes the focused offset field give its focus up.
            clickAt(here());
            click("Options.Position.X");
            drive(here(), false, false);
            Check(!offset.IsEditing() && offset.Text() == L"-5" && offsetMs() == -5,
                  "A position edit starting makes the offset field give the focus up.");
            Check(panel.HandleKey('3', router) && panel.HandleKey(VK_BACK, router),
                  "The position field takes the keys.");

            // Closing the drawer (Ctrl+O) in a drag puts the offset back at once and saves nothing.
            drive(here(), true, true);
            drive({here().x + 30, here().y}, true, false);
            const bool dragging = offset.Text() == L"25";
            panel.Toggle();
            const bool putBack = offset.Text() == L"-5";
            drive({here().x + 30, here().y}, false, true);
            Check(dragging && putBack && offsetMs() == -5,
                  "Closing the drawer in a drag puts the offset back unsaved.");
            panel.Toggle();
            panel.Update(.2);
            // Closing the drawer while a wheel or Up step waits saves the step.
            clickAt(here());
            drive(here(), false, false, {{TextInputEvent::EditKey{VK_UP, false, false, false}}});
            const bool waited = offsetMs() == -5;
            panel.Toggle();
            Check(waited && offsetMs() == -4, "Closing the drawer saves a step that waited.");
            // The checks below start from the -5 they expect, written the way the drawer saves.
            auto restoredOffset = settings.Values();
            restoredOffset.globalOffsetMs = -5;
            Check(!settings.Save(restoredOffset), "The offset goes back to -5 for the checks below.");
            // The closed drawer's box gives the keyboard up in the next keyboard turn.
            drive(here(), false, false);
            panel.Toggle();
            panel.Update(.2);
        }
        Section(panel, canvas, "Input");
        Check(!panel.OwnsKeyboard() && settings.Values().globalOffsetMs == -5,
              "Switching away from an invalid offset draft cancels only its edit state.");
        // The restart key refuses a play key and a fixed game control, then saves another key.
        const auto restartText = [&] {
            return FindNode(canvas.Root(), "Options.RestartKey").GetComponent<TextVisualComponent>()->Text();
        };
        Check(settings.Values().restartKey == DefaultRestartKey, "The restart key starts on backquote.");
        click("Options.RestartKey");
        Check(panel.OwnsKeyboard() && restartText() == L"···", "The restart key row waits for a key.");
        panel.HandleKey('K', router);
        Check(panel.OwnsKeyboard() && settings.Values().restartKey == DefaultRestartKey,
              "A play key cannot become the restart key.");
        panel.HandleKey(VK_SPACE, router);
        Check(panel.OwnsKeyboard() && settings.Values().restartKey == DefaultRestartKey,
              "A fixed game control cannot become the restart key.");
        panel.HandleKey(VK_F8, router);
        Check(!panel.OwnsKeyboard() && settings.Values().restartKey == VK_F8 && restartText() != L"···",
              "Another key becomes the restart key at once.");
        click("Options.Taiko.OpenKeys");
        canvas.Update(0);
        {
            const auto bounds = FindNode(canvas.Root(), "Options.Key.Taiko.LeftKat.0").BoundsInCanvas();
            PointerInput pointer{};
            pointer.available = true;
            pointer.position = {bounds.x + 10.0F, bounds.y + bounds.height / 2};
            pointer.leftButtonDown = pointer.leftButtonPressed = true;
            router.Process(canvas, pointer);
            Check(router.HoveredNode() == FindNode(canvas.Root(), "Options.Key.Taiko.LeftKat.0").Id(),
                  "The key modal receives pointer input above its scrim and the options drawer.");
            pointer.leftButtonDown = pointer.leftButtonPressed = false;
            pointer.leftButtonReleased = true;
            router.Process(canvas, pointer);
            static_cast<void>(canvas.TakeActions());
            router.Reset(canvas);
        }
        // A key used elsewhere moves to the chosen slot and leaves its old slot unassigned.
        const auto savedKey = [&](const char *binding, const std::size_t slot) {
            return settings.Values().modeKeys.at("Taiko").at(binding).at(slot);
        };
        const auto slotText = [&](const std::string &node) {
            return FindNode(canvas.Root(), node).GetComponent<TextVisualComponent>()->Text();
        };
        click("Options.Key.Taiko.LeftKat.1");
        panel.HandleKey('D', router);
        Check(!panel.OwnsKeyboard() && savedKey("LeftKat", 1) == 'D',
              "A key from the same column moves to the chosen slot.");
        Check(savedKey("LeftKat", 0) == 0 && slotText("Options.Key.Taiko.LeftKat.0") == L"+",
              "The primary slot that used the key becomes unassigned.");
        click("Options.Key.Taiko.LeftDon.0");
        panel.HandleKey('K', router);
        Check(!panel.OwnsKeyboard() && savedKey("LeftDon", 0) == 'K',
              "A key from another column moves to the chosen slot.");
        Check(savedKey("RightKat", 0) == 0 && slotText("Options.Key.Taiko.RightKat.0") == L"+",
              "The other column's slot that used the key becomes unassigned.");
        click("Options.Key.Taiko.LeftDon.0");
        panel.HandleKey(VK_SPACE, router);
        Check(panel.OwnsKeyboard(), "Reserved game control is rejected.");
        panel.HandleKey('S', router);
        Check(settings.Values().modeKeys.at("Taiko").at("LeftDon")[0] == 'S' && !panel.OwnsKeyboard(),
              "Primary key saved.");
        click("Options.Key.Taiko.LeftDon.2");
        panel.HandleKey(VK_F8, router);
        Check(panel.OwnsKeyboard() && savedKey("LeftDon", 2) != VK_F8, "The restart key cannot become a play key.");
        panel.HandleKey(VK_ESCAPE, router);
        Check(!panel.OwnsKeyboard(), "ESC cancels the refused play key wait.");
        click("Options.Key.Taiko.LeftDon.1");
        panel.HandleKey('A', router);
        Check(settings.Values().modeKeys.at("Taiko").at("LeftDon")[1] == 'A', "Auxiliary key saved independently.");
        click("Options.Key.Taiko.LeftDon.3");
        panel.HandleKey('G', router);
        Check(settings.Values().modeKeys.at("Taiko").at("LeftDon")[3] == 'G', "Third auxiliary slot saved.");
        auto &clear = FindNode(canvas.Root(), "Options.Key.Taiko.LeftDon.3.Clear");
        Check(!clear.IsVisible(), "The clear button stays hidden until its slot is pointed at.");
        {
            const auto slot = FindNode(canvas.Root(), "Options.Key.Taiko.LeftDon.3").BoundsInCanvas();
            PointerInput hover{};
            hover.available = true;
            hover.position = {slot.x + 8.0F, slot.y + slot.height / 2};
            router.Process(canvas, hover);
            static_cast<void>(panel.ProcessInput(InputState{}, hover.position, router.HoveredNode().value_or(NodeId{}), router));
        }
        Check(clear.IsVisible(), "Pointing at an assigned auxiliary slot shows its clear button.");
        click("Options.Key.Taiko.LeftDon.3.Clear");
        Check(settings.Values().modeKeys.at("Taiko").at("LeftDon")[3] == 0,
              "Auxiliary slot can be cleared independently.");
        Check(FindNode(canvas.Root(), "Options.Key.Taiko.LeftDon.3").GetComponent<TextVisualComponent>()->Text() == L"+",
              "An unassigned auxiliary slot shows only a faint plus.");
        // The layer closing the key dialog on its own (a Scene leaving: CloseAll) ends a key wait in it, so the next
        // key is not bound unseen.
        click("Options.Key.Taiko.RightDon.1");
        Check(panel.OwnsKeyboard(), "A key slot waits for a key.");
        canvas.Overlays().CloseAll();
        for (const Action &action : canvas.TakeActions())
            static_cast<void>(panel.ProcessAction(action));
        Check(!panel.OwnsKeyboard() && !ShownNode(FindNode(canvas.Root(), "Options.Taiko.Keys.Panel")),
              "A key dialog the layer closed drops its key wait.");
        panel.HandleKey('J', router);
        Check(!settings.Values().modeKeys.at("Taiko").contains("RightDon"),
              "No key is bound after the dialog was dismissed.");
        click("Options.Taiko.OpenKeys");
        canvas.Update(0);
        click("Options.Key.Taiko.RightDon.0");
        panel.HandleKey(VK_ESCAPE, router);
        panel.HandleKey(VK_ESCAPE, router);
        panel.HandleKey(VK_ESCAPE, router);
        panel.Update(.2);
        Check(!panel.IsVisible() && !panel.OwnsKeyboard() &&
                  !settings.Values().modeKeys.at("Taiko").contains("RightDon"),
              "ESC closes panel and cancels key capture without applying Escape as a game key.");
        auto candidate = settings.Values();
        candidate.modeKeys["FutureMode"]["Lane1"] = {'L'};
        Check(!settings.Save(candidate),
              "Other mode settings can be preserved before loading its implementation.");
        Check(!settings.WriteFile(), "The exit writes the options.");
        OptionSettings restored(settings.Path(), assets);
        Check(!restored.Load() && restored.Values().globalOffsetMs == -5 && restored.Values().windowWidth == 960,
              "Resolution, offset and all mode profiles survive restart.");
        Check(restored.Values().modeKeys == candidate.modeKeys,
              "Resolution, offset and all mode profiles survive restart.");
        Check(restored.Values().notation == TextNotation::Romanized, "The notation choice survives restart.");
        Check(restored.Values().renderRate == RenderRateMode::DisplayDouble, "The frame limit survives restart.");
        Check(restored.Values().windowMode == WindowMode::Borderless, "The window mode survives restart.");
        Check(restored.Values().audioBufferLength == 128, "The audio buffer survives restart.");
        Check(restored.Values().musicLoading == MusicLoading::DoubleBuffer, "How music is loaded survives restart.");
        Check(restored.Values().difficultyScale == DifficultyScale::Stars && restored.Values().difficultyGoal == DifficultyGoal::Perfect,
              "The difficulty's number and goal survive restart.");
        Check(restored.Values().difficultyType == DifficultyType::Physical, "The difficulty's type survives restart.");
        Check(restored.Values().windowPosition == WindowPosition{100, 270}, "The screen position survives restart.");
        Check(restored.Values().restartKey == VK_F8, "The restart key survives restart.");
        candidate.windowWidth = 0;
        Check(settings.Save(candidate).has_value(), "Invalid saved resolution rejected.");
        candidate = settings.Values();
        candidate.modeKeys["Bad]\nsection"]["Lane1"] = {'L'};
        Check(settings.Save(candidate).has_value(), "Mode names cannot inject INI sections.");
        panelOwner.reset();
    }

    // The screen goes (the drawer is destroyed) while a box still waits with a step, for each box in turn. A waiting
    // resolution step is dropped: the window service may not be used once the screen shuts down. The offset's step is
    // saved. Nothing is drawn again on the way out.
    void TestStepsAtShutdown(const std::filesystem::path &folder)
    {
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings(folder / "Shutdown.ini", assets);
        std::string error;
        Check(!settings.Load(), "Create the shutdown fixture.");
        AudioSystem audio;
        Check(Done(audio.Initialize({}, &CreateBackend, &CreateClip), error), "Initialize the shutdown audio fixture.");
        TextCatalog texts{assets};
        TestWindow window;
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const std::vector<TextInputEvent> up{{TextInputEvent::EditKey{VK_UP, false, false, false}}};
        constexpr std::array Boxes{"Options.Resolution.Height", "Options.Resolution.Width", "Options.Offset.Input"};
        for (const std::string_view name : Boxes)
        {
            const OptionValues before = settings.Values();
            const WindowResolution size = window.size;
            const int resizes = window.resizes;
            {
                Visual2DCanvas canvas;
                std::optional<OptionsPanel> panelOwner(std::in_place, canvas, audio, texts, settings, skinSelection,
                                                       *themeOwner, &window);
                auto &panel = *panelOwner;
                panel.Toggle();
                panel.Update(.2);
                Visual2DInputRouter router;
                Visual2DKeyboardRouter keyboard;
                auto &node = FindNode(canvas.Root(), name);
                Reveal(canvas, node);
                const Point at = Centre(node);
                Drive(panel, canvas, router, keyboard, at, true, true);
                Drive(panel, canvas, router, keyboard, at, false, true);
                Drive(panel, canvas, router, keyboard, at, false, false, up);
                Check(panel.OwnsKeyboard(), "A box waits with a step as the screen goes.");
                panelOwner.reset();
            }
            if (name == "Options.Offset.Input")
            {
                Check(settings.Values().globalOffsetMs == before.globalOffsetMs + 1,
                      "The offset's waiting step is saved as the screen goes.");
                continue;
            }
            Check(window.size == size && window.resizes == resizes,
                  "A waiting resolution step resizes nothing on the way out.");
            const auto &after = settings.Values();
            Check(after.windowWidth == before.windowWidth && after.windowHeight == before.windowHeight,
                  "A waiting resolution step is not saved on the way out.");
        }
    }
    void TestAlert()
    {
        Visual2DCanvas canvas;
        Visual2DInputRouter router;
        auto &under = CreateButton(canvas.Root(), {-300, 200, 80, 40}, L"", "Under");
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        std::optional<UiAlert> alertOwner(std::in_place, canvas, skinSelection, *themeOwner, nullptr);
        auto &alert = *alertOwner;
        const InputState idle;
        InputState enter, escape;
        InputStateTestAccess::Key(enter, VK_RETURN);
        InputStateTestAccess::Key(escape, VK_ESCAPE);
        const auto centre = [](const Visual2DNode &node) {
            const auto bounds = node.BoundsInCanvas();
            return Point{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
        };
        const auto click = [&](const Point point) {
            PointerInput pointer;
            pointer.available = true;
            pointer.position = point;
            pointer.leftButtonDown = pointer.leftButtonPressed = true;
            router.Process(canvas, pointer);
            pointer.leftButtonDown = pointer.leftButtonPressed = false;
            pointer.leftButtonReleased = true;
            router.Process(canvas, pointer);
        };
        const AlertContent unsaved{AlertKind::Warning, L"Unsaved changes", L"Save before leaving?",
                                   L"Songs\\Patterns\\Song\\Easy.ymp\nAccess is denied.",
                                   {{L"Discard", false, true}, {L"Cancel", false, false, true}, {L"Save", true}}};
        // A drop-down list open in the overlay layer (above the whole tree) closes when an alert shows, so the alert
        // and its buttons are on top.
        DropdownStyle listStyle;
        auto &openBox = CreateDropdown(canvas.Root(), {-100, 100, 200, 30}, {L"One", L"Two"}, listStyle, "OpenBox");
        auto &openList = ui_kit::DropdownOf(openBox);
        Check(openList.Open(canvas.Overlays()), "A list is open before the alert.");
        alert.Show(unsaved);
        Check(!openList.IsOpen() && canvas.Overlays().OpenCount() == 1, "Showing an alert closes an open list.");
        const auto panel = FindNode(canvas.Root(), "Alert.Panel").BoundsInCanvas();
        Check(alert.IsOpen() && panel.width == UiAlert::Width && std::abs(panel.x + panel.width / 2) < .01F,
              "The alert is a 480 wide panel at the Canvas centre.");
        Check(std::abs(panel.y + panel.height / 2) < .01F, "The alert is a 480 wide panel at the Canvas centre.");
        const auto band = FindNode(canvas.Root(), "Alert.Band").BoundsInCanvas();
        Check(band.height == 4 && std::abs(band.y + band.height - (panel.y + panel.height)) < .01F,
              "A 4px severity band tops the panel.");
        // Each severity has its own band colour (a table in the enum's order).
        const std::array<std::pair<AlertKind, Color>, 3> kindColours{{{AlertKind::Error, ui_colors::theme::Danger},
                                                                       {AlertKind::Warning, ui_colors::theme::Sun},
                                                                       {AlertKind::Info, ui_colors::theme::Brand}}};
        for (const auto &[kind, expected] : kindColours)
        {
            alert.Show({kind, L"Title", L"Message", L"", {{L"OK", true}}});
            const Color shown = FindNode(canvas.Root(), "Alert.Band").GetComponent<SpriteVisualComponent>()->Style().normal;
            Check(SameColor(shown, expected), "Each alert severity tops its panel with its own band colour.");
        }
        alert.Show(unsaved);
        const auto discard = alert.ButtonNode(0)->BoundsInCanvas(), cancel = alert.ButtonNode(1)->BoundsInCanvas();
        const auto save = alert.ButtonNode(2)->BoundsInCanvas();
        Check(std::abs(save.x + save.width - (panel.x + panel.width - 28)) < .01F &&
                  std::abs(cancel.x + cancel.width + 8 - save.x) < .01F,
              "The primary button ends the right group, after the other buttons in order.");
        Check(std::abs(discard.x - (panel.x + 28)) < .01F && save.height == 40 && save.y == cancel.y,
              "An irreversible action stands apart at the left on the same 40px row.");

        // An alert over an open dialog sits on top of it; the dialog stays open below.
        {
            Modal dialog(canvas, themeOwner->Dialog(), "Behind");
            dialog.SetPanelSize({600, 400});
            dialog.Open();
            alert.Show(unsaved);
            PointerInput hover;
            hover.position = centre(*alert.ButtonNode(2));
            router.Process(canvas, hover);
            Check(dialog.IsOpen() && router.HoveredNode() == alert.ButtonNode(2)->Id(),
                  "An alert opened over a dialog is on top and the dialog stays open.");
            // A plain button's underline turns cobalt while pointed, an irreversible one's red (UiTheme styles).
            const auto underline = [](const Visual2DNode &button) {
                for (const auto &child : button.Children())
                    if (child->Name() == "Button.Underline")
                        return child->GetComponent<SpriteVisualComponent>()->Style().normal;
                return Color{};
            };
            canvas.Update(0);
            const Color cancelRest = underline(*alert.ButtonNode(1)), discardRest = underline(*alert.ButtonNode(0));
            hover.position = centre(*alert.ButtonNode(1));
            router.Process(canvas, hover);
            canvas.Update(0);
            Check(SameColor(underline(*alert.ButtonNode(1)), ui_colors::theme::Brand) &&
                      !SameColor(cancelRest, ui_colors::theme::Brand),
                  "A plain alert button's underline turns cobalt while pointed.");
            hover.position = centre(*alert.ButtonNode(0));
            router.Process(canvas, hover);
            canvas.Update(0);
            Check(SameColor(underline(*alert.ButtonNode(0)), ui_colors::theme::Danger) &&
                      !SameColor(discardRest, ui_colors::theme::Danger),
                  "An irreversible button's underline turns red while pointed.");
            const auto line = [&](const Visual2DNode &button) {
                for (const auto &child : button.Children())
                    if (child->Name() == "Button.Underline")
                        return child->BoundsInCanvas();
                return Rect{};
            };
            Check(std::abs(line(*alert.ButtonNode(1)).y - alert.ButtonNode(1)->BoundsInCanvas().y) < .01F &&
                      line(*alert.ButtonNode(1)).height == 2,
                  "The underline is 2px along the button's bottom edge.");
            router.Reset(canvas);
        }
        // A 4:3 screen keeps the 480 wide alert whole; a resize places it at the new centre at once.
        canvas.SetFixedLogicalSize({960, 720});
        {
            const auto narrow = FindNode(canvas.Root(), "Alert.Panel").BoundsInCanvas();
            Check(narrow.width == UiAlert::Width && std::abs(narrow.x + narrow.width / 2) < .01F,
                  "A 4:3 screen keeps the alert's size and centre.");
        }
        canvas.SetFixedLogicalSize({400, 720});
        {
            const auto tiny = FindNode(canvas.Root(), "Alert.Panel").BoundsInCanvas();
            Check(std::abs(tiny.width - 400) < .5F && std::abs(tiny.x + tiny.width / 2) < .01F,
                  "Only a screen narrower than the alert scales it down.");
        }
        canvas.SetFixedLogicalSize({1280, 720});
        // Showing an alert closes an open hint too.
        {
            alert.Hide(); // It covers the hinted control.
            Tooltip tip(canvas, themeOwner->Tooltip());
            auto &hinted = CreateButton(canvas.Root(), {300, -300, 80, 40}, L"", "Hinted");
            TooltipContent hint;
            hint.label = L"Hint";
            tip.Set(hinted, hint);
            PointerInput rest;
            rest.position = centre(hinted);
            rest.elapsedSeconds = 1.0;
            router.Process(canvas, rest);
            tip.Update(idle, router);
            Check(tip.IsShown(), "A hint shows before the alert.");
            alert.Show(unsaved);
            Check(!tip.IsShown(), "Showing an alert closes an open hint.");
            static_cast<void>(canvas.RemoveNode(hinted.Id()));
        }
        Check(!alert.Update(enter) && alert.IsOpen(), "The key that led to an alert does not answer it.");
        Check(alert.Update(enter) == 2U && !alert.IsOpen(), "Enter chooses the primary button.");
        alert.Show(unsaved);
        static_cast<void>(alert.Update(idle));
        Check(alert.Update(escape) == 1U && !alert.IsOpen(), "Esc chooses the cancel button.");
        alert.Show(unsaved);
        static_cast<void>(alert.Update(idle));
        click(centre(*alert.ButtonNode(0)));
        alert.ProcessActions(canvas.TakeActions());
        Check(alert.Update(idle) == 0U && !alert.IsOpen(), "Clicking a button chooses it.");

        alert.Show(unsaved);
        static_cast<void>(alert.Update(idle));
        click(centre(under));
        Check(canvas.TakeActions().empty() && !alert.Update(idle) && alert.IsOpen(),
              "A press on the scrim neither closes the alert nor reaches the control under it.");

        alert.Show({AlertKind::Error, L"Conversion failed", L"", L"", {{L"OK", true}}});
        static_cast<void>(alert.Update(idle));
        Check(!FindNode(canvas.Root(), "Alert.Detail").IsVisible() && alert.Update(escape) == 0U,
              "Without a cancel button Esc answers a single-button alert; an empty detail has no box.");

        std::wstring longDetail;
        for (int line = 0; line < 20; ++line)
            longDetail += L"line " + std::to_wstring(line) + L"\n";
        alert.Show({AlertKind::Info, L"Details", L"", longDetail, {{L"OK", true}}});
        auto &box = FindNode(canvas.Root(), "Alert.Detail");
        auto &text = FindNode(box, "Text");
        const auto boxBounds = box.BoundsInCanvas();
        const float before = text.BoundsInCanvas().y;
        Check(boxBounds.height == 120, "A long diagnosis is held in a 120px box.");
        PointerInput wheel;
        wheel.available = true;
        wheel.position = centre(box);
        wheel.wheelDelta = -1;
        router.Process(canvas, wheel);
        Check(text.BoundsInCanvas().y > before, "The wheel scrolls the diagnosis inside its box.");
        alert.Hide();
        Check(!alert.IsOpen() && !alert.Update(enter), "A hidden alert answers nothing.");
        // Short stress: 200 alerts in a row with three buttons, then one. Each replaces the buttons, ending their
        // borrows before it removes their nodes; the last alert has exactly its one button.
        for (int round = 0; round < 200; ++round)
        {
            alert.Show(unsaved);
            alert.Show({AlertKind::Error, L"Conversion failed", L"", L"", {{L"OK", true}}});
        }
        Check(alert.ButtonNode(0) != nullptr && alert.ButtonNode(1) == nullptr,
              "200 alerts leave the last one's button only.");
        alert.Hide();
        router.Reset(canvas);
        alertOwner.reset();
    }

    // The name dialog: a name longer than its field opens cut with the reason, and the cut text is never taken; an
    // edited name is. Enter and Escape answer it with no focused field.
    void TestNameDialog()
    {
        Visual2DCanvas canvas;
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        UiNameDialog dialog(canvas, skinSelection, *themeOwner, "Name", nullptr);
        const auto status = [&] {
            return std::wstring(FindNode(canvas.Root(), "Name.StatusText").GetComponent<TextVisualComponent>()->Text());
        };
        const auto press = [](const std::uint16_t key) {
            InputState input;
            InputStateTestAccess::Key(input, key);
            return input;
        };
        const std::wstring longName(1200, L'n');
        dialog.Open({L"Rename", L"Name", L"OK", L"Cancel", longName, L"Too long"});
        auto &field = FindNode(canvas.Root(), "Name.Field");
        Check(dialog.IsOpen() && status() == L"Too long", "A name longer than the field says so when it opens.");
        const Action ok{FindNode(canvas.Root(), "Name.Apply").Id(), Action::Clicked{}, 0};
        auto answer = dialog.ProcessAction(ok);
        Check(answer.handled && !answer.name && dialog.IsOpen(), "OK refuses the cut name.");
        answer = dialog.ProcessInput(press(VK_RETURN), KeyboardResult{});
        const bool refused = answer.handled && !answer.name;
        Check(refused && dialog.IsOpen() && status() == L"Too long",
              "Enter without a focused field is OK, and still refuses the cut name.");
        ui_modal::SetFieldText(field, L"Short");
        answer = dialog.ProcessInput(press(VK_RETURN), KeyboardResult{});
        Check(answer.name == L"Short" && dialog.IsOpen(), "An edited name is handed to the opener, which decides.");
        dialog.Refuse(L"Taken");
        Check(dialog.IsOpen() && status() == L"Taken", "A name the opener refuses keeps the dialog open with why.");
        dialog.Close();
        Check(!dialog.IsOpen(), "The opener closes the dialog when it takes the name.");
        dialog.Open({L"Rename", L"Name", L"OK", L"Cancel", L"Kept", L"Too long"});
        Check(status().empty(), "A name that fits opens without a reason.");
        answer = dialog.ProcessInput(press(VK_ESCAPE), KeyboardResult{});
        Check(answer.handled && !answer.name && !dialog.IsOpen(), "Escape without a focused field cancels.");
        dialog.Open({L"Rename", L"Name", L"OK", L"Cancel", L"Kept", L"Too long"});
        answer = dialog.ProcessInput(press(VK_RETURN), KeyboardResult{true});
        Check(!answer.handled && dialog.IsOpen(), "A key the focused field took is not the dialog's.");
        canvas.Overlays().CloseAll();
        Check(!dialog.IsOpen(), "The layer closing it leaves it closed.");
        // Short stress: open and close ten thousand times.
        for (int round = 0; round < 10000; ++round)
        {
            dialog.Open({L"Rename", L"Name", L"OK", L"Cancel", L"Kept", L"Too long"});
            dialog.Close();
        }
        Check(!dialog.IsOpen() && canvas.Overlays().OpenCount() == 0, "Ten thousand opens leave nothing open.");
    }

    void TestActualAudio()
    {
        AudioSystem audio;
        AudioConfig config;
        config.allowNoSoundFallback = false;
        std::string error;
        Check(Done(audio.Initialize(config, nullptr, nullptr), error), error.c_str());
        auto clip = Made(audio.LoadSound(std::filesystem::path(
                             L"YOUMU.Assets/Assets/Skins/Default Skin/HitSounds/TaikoMode/pop.wav")),
                         error);
        Check(clip != nullptr, error.c_str());
        Check(Done(audio.SetOutputBackend(AudioOutputBackend::Wasapi), error), error.c_str());
        Check(audio.ActiveOutput() == AudioOutputBackend::Wasapi && !audio.OutputDrivers().empty(),
              "The engine's backend must report WASAPI and its current drivers after switching.");
        const std::optional<int> activeDriver = audio.ActiveDriverIndex();
        Check(activeDriver.has_value() && Done(audio.SetOutputDriver(*activeDriver), error), error.c_str());
        Check(clip->IsValid() && clip->Poll() == AudioClipStatus{AudioClipLoadState::Ready},
              "A loaded native clip must remain usable after output/driver selection.");
        std::cout << "Actual Automatic -> WASAPI and driver selection passed (loaded clip retained).\n";
    }
    void TestSectionsAndJapanese(const std::filesystem::path &folder)
    {
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings(folder / "Sections.ini", assets);
        std::string error;
        Check(!settings.Load(), "Create section settings fixture.");
        AudioSystem audio;
        Check(Done(audio.Initialize({}, &CreateBackend, &CreateClip), error), "Initialize section audio fixture.");
        TextCatalog texts("Client/Texts/Languages");
        Visual2DCanvas canvas;
        Visual2DInputRouter router;
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        std::optional<OptionsPanel> panelOwner(std::in_place, canvas, audio, texts, settings, skinSelection, theme);
        auto &panel = *panelOwner;
        panel.Toggle(); panel.Update(.2);
        auto &viewport = FindNode(canvas.Root(), "Options.Viewport");
        auto &general = FindNode(canvas.Root(), "Options.Section.General");
        auto &audioHeader = FindNode(canvas.Root(), "Options.Section.Audio");
        Check(general.IsVisible() && audioHeader.IsVisible() && Lit(canvas, "General"),
              "All sections share one body and the first section starts lit.");
        // The rail: a button for each category, 60 apart from the top down. No game mode has one of its own.
        {
            constexpr std::array<std::string_view, 5> Names{"General", "Display", "Visual", "Audio", "Input"};
            float above = 0, headerAbove = 0;
            for (std::size_t i = 0; i < Names.size(); ++i)
            {
                auto &button = FindNode(canvas.Root(), "Options.Rail." + std::string(Names[i]));
                auto &header = FindNode(canvas.Root(), "Options.Section." + std::string(Names[i]));
                const float top = Top(button), headerTop = Top(header);
                Check(button.IsVisible() && FindNode(button, "Icon").IsVisible(), "Every category has its rail button with an icon.");
                Check(header.IsVisible() && FindNode(canvas.Root(), "Options.Section." + std::string(Names[i]) + ".Icon").IsVisible(),
                      "Every category has its section header with an icon.");
                Check(i == 0 || (std::abs(above - top - 60) < .01F && headerTop < headerAbove),
                      "The categories follow each other down the rail and down the body in one order.");
                Check(TextOf(FindNode(button, "Label")) == TextOf(header), "The rail and the header name a category alike.");
                above = top;
                headerAbove = headerTop;
            }
            Check(FindNode(canvas.Root(), "Options.Rail").Children().size() == Names.size(), "The rail has no other button.");
        }
        Check(!Lit(canvas, "Audio"), "All sections share one body and the first section starts lit.");
        Check(std::abs(Top(viewport) - Top(general) - 22) < .01F, "The first section starts at the top of the body.");

        // A rail click brings its section to the top and lights it until the body is scrolled by hand.
        Section(panel, canvas, "Audio");
        Check(Lit(canvas, "Audio") && !Lit(canvas, "General") && std::abs(Top(viewport) - Top(audioHeader) - 22) < .01F,
              "A rail click scrolls its section to the top of the body.");
        // The short section at the end cannot be scrolled to the top: it stays lit after its rail click, with the body at its
        // very bottom.
        Section(panel, canvas, "Input");
        Check(Lit(canvas, "Input") && !Lit(canvas, "Audio"),
              "The last section stays lit after its rail click even though the body cannot scroll it to the top.");
        // By hand it is lit only at the very bottom, and then the section hanging at the top.
        InputState wheel;
        InputStateTestAccess::Wheel(wheel, 1);
        static_cast<void>(panel.ProcessInput(wheel, Point{-500, 0}, {}, router));
        Check(Lit(canvas, "Audio") && !Lit(canvas, "Input"), "One wheel step off the bottom lights the section before the last.");
        std::vector<std::string> lit;
        for (int step = 0; step < 8; ++step)
        {
            static_cast<void>(panel.ProcessInput(wheel, Point{-500, 0}, {}, router));
            for (const char *name : {"General", "Display", "Visual", "Audio", "Input"})
                if (Lit(canvas, name) && (lit.empty() || lit.back() != name))
                    lit.emplace_back(name);
        }
        Check(lit == std::vector<std::string>{"Audio", "Visual"},
              "Scrolling on by hand lights the section hanging at the top, and none is lit out of turn.");
        // Down again a step at a time: every section is lit in the rail's order, each once.
        InputStateTestAccess::Wheel(wheel, 10);
        for (int i = 0; i < 10; ++i)
            static_cast<void>(panel.ProcessInput(wheel, Point{-500, 0}, {}, router));
        {
            std::vector<std::string> order;
            InputStateTestAccess::Wheel(wheel, -1);
            for (int step = 0; step < 400 && (order.empty() || order.back() != "Input"); ++step)
            {
                std::size_t count = 0;
                for (const char *name : {"General", "Display", "Visual", "Audio", "Input"})
                {
                    if (!Lit(canvas, name))
                        continue;
                    ++count;
                    if (order.empty() || order.back() != name)
                        order.emplace_back(name);
                }
                Check(count == 1, "Exactly one section is lit at any place of the body.");
                static_cast<void>(panel.ProcessInput(wheel, Point{-500, 0}, {}, router));
            }
            Check(order == std::vector<std::string>{"General", "Display", "Visual", "Audio", "Input"},
                  "Scrolling down lights the five sections in order.");
        }
        InputStateTestAccess::Wheel(wheel, 10);
        for (int i = 0; i < 10; ++i)
            static_cast<void>(panel.ProcessInput(wheel, Point{-500, 0}, {}, router));
        Check(Lit(canvas, "General") && std::abs(Top(viewport) - Top(general) - 22) < .01F,
              "Scrolling back to the top lights the first section.");
        InputStateTestAccess::Wheel(wheel, -100);
        static_cast<void>(panel.ProcessInput(wheel, Point{-500, 0}, {}, router));
        Check(Lit(canvas, "Input"), "At the very bottom the last section is lit.");

        // An open drop-down takes the wheel; the body does not scroll under its list.
        Section(panel, canvas, "General");
        auto &languageList = ui_kit::DropdownOf(FindNode(canvas.Root(), "Options.Language.Combo"));
        static_cast<void>(languageList.Open(canvas.Overlays()));
        const float openTop = Top(general);
        InputStateTestAccess::Wheel(wheel, -1);
        static_cast<void>(panel.ProcessInput(wheel, Point{-500, 0}, {}, router));
        Check(languageList.IsOpen() && std::abs(Top(general) - openTop) < .01F,
              "An open drop-down keeps the wheel from scrolling the options body.");
        languageList.Close();
        static_cast<void>(panel.ProcessInput(wheel, Point{-500, 0}, {}, router));
        Check(std::abs(Top(general) - openTop) > 1.0F, "With the drop-down closed the wheel scrolls the body again.");
        InputStateTestAccess::Wheel(wheel, -100);
        static_cast<void>(panel.ProcessInput(wheel, Point{-500, 0}, {}, router));
        Check(Lit(canvas, "Input"), "At the very bottom the last section is lit.");

        // The bar beside the body is a hand scroll too: dragging its thumb to the top lets go of a rail-held section.
        Section(panel, canvas, "Audio");
        canvas.Update(0.0);
        auto &bar = FindNode(canvas.Root(), "Options.Scrollbar");
        const auto thumb = FindNode(bar, "Scrollbar.Thumb").BoundsInCanvas();
        Check(bar.GetComponent<ScrollbarComponent>()->IsShown() && thumb.width == 6 &&
                  std::abs(bar.BoundsInCanvas().x + bar.BoundsInCanvas().width - FindNode(canvas.Root(), "Options.Panel").BoundsInCanvas().x -
                           FindNode(canvas.Root(), "Options.Panel").BoundsInCanvas().width) < .01F,
              "The body's 12px bar with its 6px thumb runs down the drawer's right edge.");
        {
            PointerInput pointer;
            pointer.available = true;
            pointer.position = {thumb.x + thumb.width * .5F, thumb.y + thumb.height * .5F};
            pointer.leftButtonDown = pointer.leftButtonPressed = true;
            router.Process(canvas, pointer);
            pointer.leftButtonPressed = false;
            pointer.position.y += 1000.0F; // Far above the drawer: the drag follows outside it.
            router.Process(canvas, pointer);
            pointer.leftButtonDown = false;
            pointer.leftButtonReleased = true;
            router.Process(canvas, pointer);
        }
        static_cast<void>(panel.ProcessInput(InputState{}, Point{-500, 0}, {}, router));
        Check(Lit(canvas, "General") && !Lit(canvas, "Audio") && std::abs(Top(viewport) - Top(general) - 22) < .01F,
              "Dragging the bar to the top lets go of the rail-held section and lights the first one.");
        // A left drag on the body's blank area (right of the fields, left of the bar) scrolls the body.
        {
            const auto body = viewport.BoundsInCanvas();
            const float before = Top(general);
            PointerInput pointer;
            pointer.available = true;
            pointer.position = {body.x + body.width - 20.0F, body.y + body.height * .5F};
            pointer.leftButtonDown = pointer.leftButtonPressed = true;
            router.Process(canvas, pointer);
            pointer.leftButtonPressed = false;
            pointer.position.y += 40.0F;
            router.Process(canvas, pointer);
            pointer.leftButtonDown = false;
            pointer.leftButtonReleased = true;
            router.Process(canvas, pointer);
            static_cast<void>(panel.ProcessInput(InputState{}, Point{-500, 0}, {}, router));
            Check(std::abs(Top(general) - before - 40.0F) < .01F,
                  "A left drag on the body's blank area scrolls the body.");
        }
        // A bar drag cut short by Esc (which resets the router) does not come back when the drawer opens again.
        {
            canvas.Update(0.0);
            const auto held = FindNode(bar, "Scrollbar.Thumb").BoundsInCanvas();
            PointerInput pointer;
            pointer.available = true;
            pointer.position = {held.x + held.width * .5F, held.y + held.height * .5F};
            pointer.leftButtonDown = pointer.leftButtonPressed = true;
            router.Process(canvas, pointer);
            Check(panel.HandleKey(VK_ESCAPE, router), "Esc closes the drawer during a bar drag.");
            panel.Update(.2);
            panel.Toggle();
            panel.Update(.2);
            canvas.Update(0.0);
            const float before = Top(general);
            pointer.leftButtonDown = pointer.leftButtonPressed = false;
            pointer.position.y -= 60.0F;
            router.Process(canvas, pointer);
            canvas.Update(0.0);
            static_cast<void>(panel.ProcessInput(InputState{}, pointer.position, {}, router));
            Check(!bar.GetComponent<ScrollbarComponent>()->IsDragging() && std::abs(Top(general) - before) < .01F,
                  "After Esc the bar no longer follows the pointer without a button.");
        }
        InputStateTestAccess::Wheel(wheel, -100);
        static_cast<void>(panel.ProcessInput(wheel, Point{-500, 0}, {}, router));

        // Up and Down are no keys of the drawer; only the pointer resting on the rail expands its names.
        auto &rail = FindNode(canvas.Root(), "Options.Rail");
        Check(Lit(canvas, "Input"), "The last section is lit at the bottom.");
        InputState keys;
        InputStateTestAccess::Key(keys, VK_UP);
        Check(!panel.ProcessInput(keys, Point{0, 0}, {}, router) && Lit(canvas, "Input"), "Up moves to no other section.");
        panel.Update(.016);
        Check(rail.BoundsInCanvas().width == 64, "A key does not expand the rail.");
        InputState move;
        InputStateTestAccess::Move(move);
        const auto railBounds = rail.BoundsInCanvas();
        const Point onRail{railBounds.x + 20, railBounds.y + 300}, onBody{railBounds.x + 300, railBounds.y + 300};
        // Some Updates of a screen with the pointer at a place: the drawer, the router, then the drawer's input. The last
        // one takes no time and shows what the others led to.
        const auto stay = [&](const Point at, const double seconds)
        {
            for (const double elapsed : {seconds, 0.0})
            {
                panel.Update(elapsed);
                PointerInput pointer;
                pointer.position = at;
                pointer.elapsedSeconds = elapsed;
                router.Process(canvas, pointer);
                static_cast<void>(panel.ProcessInput(move, at, router.HoveredNode().value_or(NodeId{}), router));
            }
            canvas.Update(0.0);
        };
        const auto expanded = [&] { return rail.BoundsInCanvas().width == 184; };
        stay(onBody, .5);
        stay(onRail, 0.0);
        stay(onRail, .2);
        Check(rail.BoundsInCanvas().width == 64, "The rail waits before expanding under the pointer.");
        stay(onRail, .15);
        Check(expanded() && FindNode(FindNode(canvas.Root(), "Options.Rail.Audio"), "Label").IsVisible(),
              "Resting on the rail expands it over the body with section names.");
        stay(onRail, 5.0);
        Check(expanded(), "The rail stays expanded while the pointer rests there.");
        stay(onBody, .016);
        Check(rail.BoundsInCanvas().width == 64, "Leaving the expanded rail folds it at once.");
        // From one rail button to the next the stay goes on; off the rail and back it starts again.
        const auto button = [&](const std::string_view name)
        {
            const auto bounds = FindNode(canvas.Root(), "Options.Rail." + std::string(name)).BoundsInCanvas();
            return Point{bounds.x + 20, bounds.y + bounds.height / 2};
        };
        stay(button("Audio"), 0.0);
        stay(button("Audio"), .2);
        stay(button("Display"), .08);
        Check(!expanded(), "The rail does not expand before its time.");
        stay(button("Audio"), .03);
        Check(expanded(), "Moving between the rail's buttons keeps the stay.");
        stay(onBody, 0.0);
        stay(button("Audio"), 0.0);
        stay(button("Audio"), .2);
        stay(onBody, 0.0);
        stay(button("Audio"), 0.0);
        stay(button("Audio"), .2);
        Check(!expanded(), "Leaving the rail for a moment starts the stay again.");
        // Closed and opened again under a pointer at rest, the rail waits its whole time again.
        stay(button("Audio"), .15);
        Check(expanded(), "The rail expands again.");
        const Point still = button("Audio");
        panel.Toggle();
        stay(still, .05);
        panel.Toggle();
        Check(rail.BoundsInCanvas().width == 64, "Reopening starts with the rail folded.");
        stay(still, .05);
        stay(still, .2);
        Check(!expanded(), "After reopening the rail waits again.");
        stay(still, .15);
        Check(expanded(), "And then it expands.");
        stay(onBody, .2);

        // Errors stay in the footer outside the scrolling body; reopening keeps the place.
        backend->rejectExclusive = true;
        Check(panel.ProcessAction(Select(canvas, "Options.Output.Combo", 1)), "Produce a recoverable audio error.");
        auto &footer = FindNode(canvas.Root(), "Options.Footer");
        Check(footer.IsVisible() && Top(footer) <= viewport.BoundsInCanvas().y + .01F,
              "An error remains visible below the scrolling body.");
        Section(panel, canvas, "Display");
        const auto shown = Top(FindNode(canvas.Root(), "Options.Section.Display"));
        panel.Toggle();
        panel.Update(.2);
        panel.Toggle();
        panel.Update(.2);
        Check(Lit(canvas, "Display") && Top(FindNode(canvas.Root(), "Options.Section.Display")) == shown,
              "Reopening keeps the scroll position and the lit section.");
        Section(panel, canvas, "General");
        Check(panel.ProcessAction(Select(canvas, "Options.Language.Combo", 2)) && texts.CurrentLanguage() == Language::Japanese,
              "Japanese explanations can be selected and persisted.");
        Check(panel.ProcessAction(Select(canvas, "Options.Output.Combo", 1)), "Produce the audio error in Japanese.");
        backend->rejectExclusive = false;
        const auto status = FindNode(canvas.Root(), "Options.Status").GetComponent<TextVisualComponent>()->Text();
        Check(FindNode(canvas.Root(), "Options.Title").GetComponent<TextVisualComponent>()->Text() == L"Options" &&
                  FindNode(FindNode(canvas.Root(), "Options.Rail.Display"), "Label")
                          .GetComponent<TextVisualComponent>()->Text() == L"Display" &&
                  status.find(texts.Get(Language::Japanese, "Options.audioError")) != std::wstring_view::npos,
              "Japanese changes explanations while captions and section names remain English.");
        Check(!settings.WriteFile(), "The exit writes the options.");
        OptionSettings restored(settings.Path(), assets);
        Check(!restored.Load() && restored.Values().language == Language::Japanese,
              "The ja setting survives restart with the existing INI field.");
        // Rail buttons keep their expanded width; only the icon column shows while the rail is folded.
        const auto click = [&](std::string_view name, const bool railButton = false)
        {
            const auto b = FindNode(canvas.Root(), name).BoundsInCanvas();
            PointerInput pointer;
            pointer.available = true;
            pointer.position = {railButton ? b.x + 32 : b.x + b.width / 2, b.y + b.height / 2};
            pointer.leftButtonDown = pointer.leftButtonPressed = true;
            router.Process(canvas, pointer);
            pointer.leftButtonDown = pointer.leftButtonPressed = false;
            pointer.leftButtonReleased = true;
            router.Process(canvas, pointer);
            for (const auto &action : canvas.TakeActions()) static_cast<void>(panel.ProcessAction(action));
        };
        click("Options.Language.Combo");
        Check(Combo(canvas, "Options.Language.Combo").IsOpen(), "Open the actual General popup.");
        click("Options.Rail.Display", true);
        Check(!Combo(canvas, "Options.Language.Combo").IsOpen() && !Lit(canvas, "Display"),
              "A press outside an open list only closes it; the control underneath does not act.");
        click("Options.Rail.Visual", true);
        Check(Lit(canvas, "Visual"), "With the list closed the rail click moves to its section.");
        static_cast<void>(panel.ProcessInput(InputState{}, std::nullopt, {}, router));
        const auto skin = FindNode(canvas.Root(), "Options.Skin.Combo").BoundsInCanvas();
        PointerInput hover;
        hover.available = true;
        hover.position = {skin.x + skin.width / 2, skin.y + skin.height / 2};
        router.Process(canvas, hover);
        Check(router.HoveredNode() == FindNode(canvas.Root(), "Options.Skin.Combo").Id(),
              "The next hit test must target the field now under the pointer.");
        panelOwner.reset();
    }

    // Taiko's own option under Visual's difficulty: the tool's tabs and under them the list of the easiest and the tool's ways of playing, which
    // every shown chart difficulty follows (App/TaikoSettings.h).
    void TestTaikoStyle(const std::filesystem::path &folder)
    {
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings(folder / "Taiko.ini", assets);
        std::string error;
        Check(!settings.Load(), "Create Taiko style settings fixture.");
        AudioSystem audio;
        Check(Done(audio.Initialize({}, &CreateBackend, &CreateClip), error), "Initialize Taiko style audio fixture.");
        TextCatalog texts("Client/Texts/Languages");
        Visual2DCanvas canvas;
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        std::optional<OptionsPanel> panelOwner(std::in_place, canvas, audio, texts, settings, skinSelection, *themeOwner);
        auto &panel = *panelOwner;
        panel.Toggle();
        panel.Update(.2);
        Section(panel, canvas, "Visual");
        const auto styles = DifficultyRules::Styles();
        const auto &tabs = ui_kit::TabsOf(FindNode(canvas.Root(), "Options.DifficultyStyle.Tabs"));
        const auto &list = Combo(canvas, "Options.DifficultyStyle.Combo");
        const auto basis = [&settings] { return TaikoDifficultyBasis(settings.Values()); };
        // The list of one tool: the easiest, then its ways of playing in the module's order by their shown names.
        const auto rowsOf = [&](const DifficultyTool tool) {
            std::vector<std::wstring> rows{std::wstring(texts.Get("Difficulty.styleEasiest"))};
            for (const std::size_t style : StylesOf(tool))
                rows.push_back(DifficultyStyleName(texts, styles[style].name));
            return rows;
        };
        const auto shows = [&](const DifficultyTool tool, const std::size_t row) {
            return tabs.Chosen() == static_cast<std::size_t>(tool) && list.Items() == rowsOf(tool) && list.SelectedIndex() == row;
        };
        const auto pickTool = [&](const std::size_t tool) { return panel.ProcessAction(Select(canvas, "Options.DifficultyStyle.Tabs", tool)); };
        const auto pickRow = [&](const std::size_t row) { return panel.ProcessAction(Select(canvas, "Options.DifficultyStyle.Combo", row)); };

        const auto labels = tabs.Tabs() | std::views::transform(&Tab::label);
        Check(TextOf(FindNode(canvas.Root(), "Options.DifficultyStyle.Label")) == L"Taiko style" &&
                  std::ranges::equal(labels, std::array<std::wstring_view, 2>{L"Keyboard", L"Drum"}) &&
                  texts.Get("Difficulty.styleEasiest") == L"Easiest",
              "The mode's option is named after the mode, with a Keyboard and a Drum tab.");
        Check(basis() == DifficultyBasis{} && shows(DifficultyTool::Keyboard, 0) && rowsOf(DifficultyTool::Keyboard).size() > 2,
              "It starts on the keyboard's easiest, over the keyboard's ways of playing.");
        {
            // The tabs stand above the list inside the drawer's field column.
            const auto tabBounds = FindNode(canvas.Root(), "Options.DifficultyStyle.Tabs").BoundsInCanvas();
            const auto listBounds = FindNode(canvas.Root(), "Options.DifficultyStyle.Combo").BoundsInCanvas();
            Check(std::abs(tabBounds.y - (listBounds.y + listBounds.height) - 8) < .01F && tabBounds.height == 40 &&
                      listBounds.height == 40,
                  "The list hangs 8px under the tabs.");
            Check(tabBounds.x == listBounds.x && tabBounds.width == listBounds.width, "It is as wide as they are.");
        }

        // Every row of both tools saves its own way of playing and shows it.
        for (const auto &tool : DifficultyToolChoices)
        {
            const auto index = static_cast<std::size_t>(tool.value);
            const auto own = StylesOf(tool.value);
            Check(pickTool(index) && basis() == DifficultyBasis{tool.value, std::nullopt} && shows(tool.value, 0),
                  "A tool starts from its easiest way of playing and lists its own.");
            for (std::size_t row = own.size(); row > 0; --row)
                Check(pickRow(row) && basis() == DifficultyBasis{tool.value, own[row - 1]} && shows(tool.value, row),
                      "Choosing a way of playing saves it and shows it.");
            Check(pickRow(0) && basis() == DifficultyBasis{tool.value, std::nullopt} && shows(tool.value, 0),
                  "Easiest can be chosen again.");
        }
        // Another tool forgets the chosen way of playing; the same tool again keeps it.
        const auto drums = StylesOf(DifficultyTool::Drum), keys = StylesOf(DifficultyTool::Keyboard);
        Check(pickRow(2) && basis() == DifficultyBasis{DifficultyTool::Drum, drums[1]}, "Choose a way of playing of the drum.");
        const auto revision = settings.Revision();
        Check(pickTool(1) && basis() == DifficultyBasis{DifficultyTool::Drum, drums[1]} && shows(DifficultyTool::Drum, 2) &&
                  settings.Revision() == revision,
              "The chosen tool's tab again changes nothing.");
        Check(pickTool(0) && basis() == DifficultyBasis{} && shows(DifficultyTool::Keyboard, 0) && settings.Revision() == revision + 1,
              "Another tool goes back to the easiest, saved once.");
        Check(pickRow(keys.size()) && basis() == DifficultyBasis{DifficultyTool::Keyboard, keys.back()}, "The keyboard's last way of playing.");
        Check(pickRow(keys.size() + 1) && pickTool(2) && basis() == DifficultyBasis{DifficultyTool::Keyboard, keys.back()} &&
                  shows(DifficultyTool::Keyboard, keys.size()),
              "A row or a tool there is none of changes nothing.");

        // A value saved elsewhere shows when the drawer follows the options; so does a name it cannot use.
        auto values = settings.Values();
        SetTaikoDifficultyBasis(values, {DifficultyTool::Drum, drums.front()});
        Check(!settings.Save(values), "Save a basis outside the drawer.");
        panel.Update(.016);
        Check(shows(DifficultyTool::Drum, 1), "The drawer shows a basis saved outside it.");
        values.modeSettings[std::string(TaikoModeId)]["DifficultyStyle"] = "없는타법";
        Check(!settings.Save(values), "Save a name the module does not know.");
        panel.Update(.016);
        Check(shows(DifficultyTool::Drum, 0), "A way of playing the module does not know shows as the easiest.");
        panel.RefreshTexts();
        Check(shows(DifficultyTool::Drum, 0), "A text refresh keeps what is shown.");

        // The open list is the engine's drop-down with every row of the tool; the wheel stays with it.
        Check(pickTool(0), "Back to the keyboard.");
        auto &opened = ui_kit::DropdownOf(FindNode(canvas.Root(), "Options.DifficultyStyle.Combo"));
        static_cast<void>(opened.Open(canvas.Overlays()));
        canvas.Update(0);
        Check(opened.IsOpen() && opened.Items().size() == keys.size() + 1, "The list opens with the easiest and every way of playing.");
        opened.Close();

        // Quick choices: each is taken once and the last one stays. Every one is a change: the other tool, then one of its
        // ways of playing in place of the easiest it starts from.
        {
            constexpr int Choices = 300;
            Check(pickTool(1), "Start the quick choices from the drum.");
            const auto before = settings.Revision();
            const auto began = std::chrono::steady_clock::now();
            for (int repeat = 0; repeat < Choices; ++repeat)
            {
                Check(pickTool(static_cast<std::size_t>(repeat % 2)), "A quick tool choice is taken.");
                Check(pickRow(1 + static_cast<std::size_t>(repeat) % drums.size()), "A quick way of playing is taken.");
            }
            const auto spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began);
            const std::size_t last = 1 + static_cast<std::size_t>(Choices - 1) % drums.size();
            Check(basis() == DifficultyBasis{DifficultyTool::Drum, drums[last - 1]} && shows(DifficultyTool::Drum, last) &&
                      settings.Revision() == before + 2 * Choices,
                  "Quick choices end on the last one, each saved once.");
            std::cout << "Options difficulty style stress: " << 2 * Choices << " choices in " << spent.count() << " ms." << std::endl;
        }
        Check(!settings.WriteFile(), "The exit writes the options.");
        OptionSettings restored(settings.Path(), assets);
        Check(!restored.Load() && TaikoDifficultyBasis(restored.Values()) == basis(), "The chosen way of playing survives a restart.");
        panelOwner.reset();
    }

    // The Visual category: the skin and the difficulty, each under its small heading, with the mode's own option at the
    // end of the difficulty's. The options moved here from Display and a Taiko category keep their entries of Option.ini.
    void TestVisualCategory(const std::filesystem::path &folder)
    {
        const BuiltInAssets assets = InstallTestAssets();
        const auto drums = StylesOf(DifficultyTool::Drum), keys = StylesOf(DifficultyTool::Keyboard);
        const auto styles = DifficultyRules::Styles();
        const std::string style(styles[drums[1]].name);
        // As the game wrote them when they stood elsewhere.
        const std::array entries{std::string("DifficultyScale=sr"), std::string("DifficultyGoal=90"), std::string("DifficultyType=physical"),
                                 std::string("DifficultyTool=drum"), "DifficultyStyle=" + style};
        {
            std::ofstream file(folder / "Visual.ini", std::ios::binary);
            file << "[Display]\n" << entries[0] << '\n' << entries[1] << '\n' << entries[2] << "\n[Mode.Taiko]\n" << entries[3] << '\n'
                 << entries[4] << '\n';
        }
        OptionSettings settings(folder / "Visual.ini", assets);
        std::string error;
        Check(!settings.Load() && !settings.LoadWarning(), "An Option.ini from before is read without a warning.");
        AudioSystem audio;
        Check(Done(audio.Initialize({}, &CreateBackend, &CreateClip), error), "Initialize Visual category audio fixture.");
        TextCatalog texts("Client/Texts/Languages");
        Visual2DCanvas canvas;
        Visual2DInputRouter router;
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        std::optional<OptionsPanel> panelOwner(std::in_place, canvas, audio, texts, settings, skinSelection, *themeOwner);
        auto &panel = *panelOwner;
        panel.Toggle();
        panel.Update(.2);
        Section(panel, canvas, "Visual");
        const auto node = [&](const std::string &name) -> Visual2DNode & { return FindNode(canvas.Root(), "Options." + name); };
        const auto chosen = [&](const std::string &name) { return Combo(canvas, "Options." + name + ".Combo").SelectedIndex(); };
        const auto &tools = ui_kit::TabsOf(node("DifficultyStyle.Tabs"));
        Check(chosen("DifficultyScale") == 1 && chosen("DifficultyGoal") == 4 && chosen("DifficultyType") == 1,
              "The common difficulty options show the saved values.");
        Check(tools.Chosen() == 1U && chosen("DifficultyStyle") == 2, "The mode's option shows the saved way of playing.");

        // From the top down, nothing over another, and all of it between the headers of Visual and Audio.
        const std::array order{"Section.Visual", "Heading.Skin", "Skin.Combo", "SkinMix.Open", "Heading.Difficulty",
                               "DifficultyScale.Label", "DifficultyScale.Combo", "DifficultyGoal.Label", "DifficultyGoal.Combo",
                               "DifficultyType.Label", "DifficultyType.Combo", "DifficultyStyle.Label", "DifficultyStyle.Tabs",
                               "DifficultyStyle.Combo", "Section.Audio"};
        const auto above = std::ranges::adjacent_find(order, [&](const char *upper, const char *lower) {
            return node(upper).BoundsInCanvas().y < Top(node(lower)) - .01F;
        });
        Check(above == order.end(), above == order.end() ? "" : *above);
        Check(TextOf(node("Heading.Skin")) == L"Skin" && TextOf(node("Heading.Difficulty")) == L"Difficulty", "The small headings name their options.");
        Check(TextOf(node("DifficultyScale.Label")) == L"Scale" && TextOf(node("DifficultyGoal.Label")) == L"Goal" &&
                  TextOf(node("DifficultyType.Label")) == L"Type",
              "Under the heading the captions do not repeat it.");
        for (const std::string name : {"Heading.Skin", "Heading.Difficulty"})
        {
            const auto caption = node(name).BoundsInCanvas(), line = node(name + ".Line").BoundsInCanvas();
            const auto field = node("Skin.Combo").BoundsInCanvas();
            Check(line.height == 1 && std::abs(line.y + .5F - caption.y - caption.height / 2) < .01F,
                  "A heading's line runs through the middle of its caption.");
            Check(caption.x == field.x && line.x > caption.x + 20 && std::abs(line.x + line.width - field.x - field.width) < .01F,
                  "It runs from behind the caption to the fields' right edge.");
        }

        // Another tool changes the list under it and leaves the common options alone; each choice is in the file under its
        // old entry.
        const auto pick = [&](const std::string &name, const std::size_t index) { return panel.ProcessAction(Select(canvas, "Options." + name, index)); };
        Check(pick("DifficultyStyle.Tabs", 0) && chosen("DifficultyStyle") == 0 &&
                  Combo(canvas, "Options.DifficultyStyle.Combo").Items().size() == keys.size() + 1,
              "Another tool lists its own ways of playing, from the easiest.");
        Check(pick("DifficultyStyle.Tabs", 1) && pick("DifficultyStyle.Combo", 2), "Back to the drum's way of playing.");
        Check(pick("DifficultyGoal.Combo", 0) && pick("DifficultyGoal.Combo", 4), "Another goal and back.");
        Check(chosen("DifficultyScale") == 1 && chosen("DifficultyType") == 1, "A choice leaves the others alone.");
        Check(!settings.WriteFile(), "The exit writes the options.");
        {
            std::ifstream file(settings.Path(), std::ios::binary);
            const std::string written{std::istreambuf_iterator<char>(file), {}};
            for (const auto &entry : entries)
                Check(written.find(entry + "\r\n") != std::string::npos, entry.c_str());
        }

        // Short stress: open and close the drawer, go to every section and open and close every list of Visual. Nothing is
        // left over, and the last place stands.
        {
            constexpr int Rounds = 500;
            const std::array sections{"General", "Display", "Visual", "Audio", "Input"};
            const std::array lists{"Options.Skin.Combo", "Options.DifficultyScale.Combo", "Options.DifficultyGoal.Combo",
                                   "Options.DifficultyType.Combo", "Options.DifficultyStyle.Combo"};
            canvas.Update(0);
            const auto nodes = CountNodes(canvas.Root());
            const auto began = std::chrono::steady_clock::now();
            for (int round = 0; round < Rounds; ++round)
            {
                for (const char *name : sections)
                {
                    Section(panel, canvas, name);
                    Check(Lit(canvas, name), "A quick rail click lights its section.");
                }
                auto &list = Combo(canvas, lists[static_cast<std::size_t>(round) % lists.size()]);
                Section(panel, canvas, "Visual");
                static_cast<void>(list.Open(canvas.Overlays()));
                Check(list.IsOpen() && canvas.Overlays().OpenCount() == 1, "A list opens over the drawer.");
                // By turns the rail, the same list and the closing drawer end it.
                if (round % 3 == 0)
                    Section(panel, canvas, "Display");
                else if (round % 3 == 1)
                    list.Close();
                panel.Toggle();
                panel.Update(.2);
                Check(!list.IsOpen() && !panel.IsVisible(), "The closed drawer leaves no list open.");
                panel.Toggle();
                panel.Update(.2);
                canvas.Update(0);
            }
            const auto spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began);
            Check(canvas.Overlays().OpenCount() == 0 && CountNodes(canvas.Root()) == nodes, "The rounds leave no node behind.");
            Check(chosen("DifficultyScale") == 1 && chosen("DifficultyStyle") == 2, "And no option changed.");
            std::cout << "Options Visual stress: " << Rounds << " rounds in " << spent.count() << " ms." << std::endl;
        }
        panelOwner.reset();
    }

    // The game's half of a hint: a shortcut written L"Ctrl+O" or L"Esc / Enter" becomes key chips and joins, drawn
    // by the engine tooltip in the theme's look and with its times (how they are kept and the placement are the engine's tests).
    void TestTooltipHints()
    {
        const auto keysOf = [](const PhantomCore::TooltipContent &content) {
            std::wstring joined;
            for (const auto &key : content.keys)
                joined += (key.joinBefore == TooltipJoin::Chord         ? L"+"
                           : key.joinBefore == TooltipJoin::Alternative ? L"/"
                                                                        : L"") +
                          key.text;
            return joined;
        };
        Check(keysOf(ui_kit::Hint(L"Options", L"Ctrl+O")) == L"Ctrl+O", "Ctrl+O is a chord of two chips.");
        Check(keysOf(ui_kit::Hint(L"", L"Esc / Enter")) == L"Esc/Enter", "Esc / Enter offers two alternatives.");
        Check(keysOf(ui_kit::Hint(L"", L"Ctrl+Shift+S / F12")) == L"Ctrl+Shift+S/F12",
              "Chords and alternatives combine.");
        const auto plain = ui_kit::Hint(L"Stop");
        Check(plain.keys.empty() && plain.label == L"Stop" && !plain.Empty(), "A hint without keys is its label.");
        Check(ui_kit::Hint(L"").Empty(), "An empty hint removes the control's hint.");

        Visual2DCanvas canvas;
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        Tooltip tooltip{canvas, themeOwner->Tooltip()};
        auto &button = CreateButton(canvas.Root(), {-100, -20, 80, 40}, L"", "Target");
        tooltip.Set(button, ui_kit::Hint(L"Options", L"Ctrl+O"));
        const InputState idle;
        Visual2DInputRouter router;
        const auto rest = [&](const double seconds)
        {
            const auto bounds = button.BoundsInCanvas();
            PointerInput pointer;
            pointer.position = {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
            pointer.elapsedSeconds = seconds;
            router.Process(canvas, pointer);
            tooltip.Update(idle, router);
        };
        rest(0.0);
        rest(.49);
        Check(!tooltip.IsShown(), "The game's hints wait half a second.");
        rest(.02);
        const auto &times = themeOwner->Tooltip();
        Check(tooltip.IsShown() && times.warmDelaySeconds == .06 && times.warmSeconds == .3,
              "The next hint comes 0.06 s after the pointer when the last one went less than 0.3 s ago.");
        std::size_t chips = 0, joins = 0;
        for (const auto &child : FindNode(canvas.Root(), "Tooltip").Children())
        {
            chips += child->Name() == "Tooltip.Key" ? 1 : 0;
            joins += child->Name() == "Tooltip.Join" ? 1 : 0;
        }
        const auto plate = tooltip.PlateBounds().value_or(Rect{});
        Check(chips == 2 && joins == 1, "The options hint shows its two key chips joined by a plus.");
        Check(themeOwner->Tooltip().chordJoinWidth == 8 && themeOwner->Tooltip().alternativeJoinWidth == 14,
              "A plus is 8 wide and a slash 14, as the hints always had.");
        Check(tooltip.IsShown() && plate.height == 32, "A hint with key chips sits on a 32-high plate.");
        const auto *label = FindNode(canvas.Root(), "Tooltip.Label").GetComponent<TextVisualComponent>();
        Check(label->FontSize() == 13 && label->TextColor().red == 1, "Hints are 13px white text.");
    }

    float Alpha(Visual2DNode &node)
    {
        return node.GetComponent<SpriteVisualComponent>()->Style().normal.alpha;
    }
    PointerInput Pointer(Point position, bool down, bool pressed, bool released = false)
    {
        PointerInput pointer;
        pointer.position = position;
        pointer.leftButtonDown = down;
        pointer.leftButtonPressed = pressed;
        pointer.leftButtonReleased = released;
        return pointer;
    }

    // Alt+wheel: 5% per notch on the chosen volume, kept within its range, and no screen sees that wheel turn.
    void TestAltWheelVolume()
    {
        constexpr AudioVolumes half{50, 50, 50};
        Check(StepVolume(half, VolumeTarget::Master, 1) == AudioVolumes{55, 50, 50} &&
                  StepVolume(half, VolumeTarget::Music, -2) == AudioVolumes{50, 40, 50},
              "One wheel notch moves the chosen volume by 5%.");
        Check(StepVolume({100, 0, 100}, VolumeTarget::Master, 1).master == 100 &&
                  StepVolume({100, 0, 100}, VolumeTarget::Music, -1).music == 0,
              "Alt+wheel keeps the master within 0..100%.");
        Check(StepVolume({100, 0, 100}, VolumeTarget::Effects, 3).effects == 115 &&
                  StepVolume({100, 190, 100}, VolumeTarget::Music, 3).music == 200 &&
                  StepVolume({100, 200, 200}, VolumeTarget::Effects, 1).effects == 200,
              "Alt+wheel takes music and effects past 100% up to 200%.");
        // Less than a notch a frame adds up; turning back or Alt let go starts again.
        WheelNotches wheel;
        int turned = 0;
        for (int frame = 0; frame < 40; ++frame)
            turned += wheel.Turn(.125F);
        Check(turned == 5, "Forty eighths of a notch are five notches.");
        Check(wheel.Turn(.75F) == 0 && wheel.Turn(-.75F) == 0 && wheel.Turn(-.25F) == -1, "Turning back starts again.");
        Check(wheel.Turn(.5F) == 0, "Half a notch waits.");
        wheel.Reset();
        Check(wheel.Turn(.5F) == 0 && wheel.Turn(2.5F) == 3 && wheel.Turn(-1) == -1, "Whole notches count at once.");
        Check(VolumeFillRatio(AudioVolumes{}, VolumeTarget::Music) == 100.0F / 200 &&
                  VolumeFillRatio({100, 200, 100}, VolumeTarget::Music) == 1 &&
                  VolumeFillRatio(AudioVolumes{}, VolumeTarget::Master) == 1,
              "On the Alt+wheel meters 100% fills half a music or effects track, 200% all of it, and the master's all.");
        InputState input;
        InputStateTestAccess::Wheel(input, 1);
        Check(SceneWheelDelta(input) == 1.0F, "Without Alt the screens see the wheel.");
        InputStateTestAccess::AltWheel(input, 1);
        Check(SceneWheelDelta(input) == 0.0F && input.MouseWheelDelta() == 1.0F,
              "With Alt held the wheel belongs to the volume control, not to a screen.");
    }

    // Option.ini is written once, at the game's exit (OptionSettings::WriteFile; YOUMUGame::OnClientShuttingDown calls
    // it): changes of several options are taken in memory without touching the file, one write keeps them all, a run
    // with no change writes nothing, and a refused value changes nothing and leaves nothing to write.
    void TestOptionsWrittenAtExit(const std::filesystem::path &folder)
    {
        const BuiltInAssets assets = InstallTestAssets();
        const auto file = folder / "AtExit.ini";
        {
            std::ofstream out(file);
            out << "[General]\nGlobalOffsetMs=3\n";
        }
        const auto writtenBefore = std::filesystem::last_write_time(file);
        OptionSettings settings(file, assets);
        Check(!settings.Load() && !settings.HasUnwrittenChanges() && settings.FileWrites() == 0, "The file loads.");
        auto refused = settings.Values();
        refused.volumes.master = 101;
        Check(settings.Save(refused).has_value() && !settings.HasUnwrittenChanges(),
              "A refused value changes nothing and leaves nothing to write.");
        auto values = settings.Values();
        values.volumes.music = 150;
        Check(!settings.Save(values), "A volume is taken.");
        values.language = Language::Japanese;
        values.windowPosition = WindowPosition{120, 80};
        Check(!settings.Save(values), "A language and a window position are taken.");
        values.editor.splitHeight = MaxEditorSplitHeight;
        values.globalOffsetMs = -12;
        values.keyBeamOpacity = 40;
        Check(!settings.Save(values), "An editor height, an offset and the key beam are taken.");
        Check(settings.Values().volumes.music == 150 && settings.Values().globalOffsetMs == -12,
              "Every taken value is in use at once.");
        Check(settings.HasUnwrittenChanges() && settings.FileWrites() == 0 &&
                  std::filesystem::last_write_time(file) == writtenBefore,
              "Taking values writes no file.");
        Check(!settings.WriteFile() && settings.FileWrites() == 1 && !settings.HasUnwrittenChanges(),
              "The exit writes the file once.");
        Check(!settings.WriteFile() && settings.FileWrites() == 1, "A second write with nothing new writes nothing.");
        OptionSettings nextRun(file, assets);
        Check(!nextRun.Load(), "The next run reads the file.");
        const auto &read = nextRun.Values();
        Check(read.volumes.music == 150 && read.language == Language::Japanese && read.windowPosition == WindowPosition{120, 80},
              "The next run reads the volume, the language and the window position.");
        Check(read.editor.splitHeight == MaxEditorSplitHeight && read.globalOffsetMs == -12 && read.keyBeamOpacity == 40,
              "The next run reads the editor height, the offset and the key beam.");
        const auto writtenNow = std::filesystem::last_write_time(file);
        Check(!nextRun.WriteFile() && nextRun.FileWrites() == 0 && std::filesystem::last_write_time(file) == writtenNow,
              "A run that changes nothing writes nothing at its exit.");
    }

    // Music and effects saved when their top was 300%: 201..300% reads as today's 200% top without a warning, so the
    // player's "as loud as it goes" stays; values within the range are read as they are.
    void TestFormerTopVolumes(const std::filesystem::path &folder)
    {
        const BuiltInAssets assets = InstallTestAssets();
        {
            std::ofstream file(folder / "FormerTopVolume.ini");
            file << "[Audio]\nMasterVolume=90\nMusicVolume=250\nEffectsVolume=300\n";
        }
        OptionSettings formerTop(folder / "FormerTopVolume.ini", assets);
        Check(!formerTop.Load() && formerTop.Values().volumes == AudioVolumes{90, 200, 200} &&
                  !formerTop.LoadWarning(),
              "Music at 250% and effects at 300% from an older file read as 200%, without a warning.");
        {
            std::ofstream file(folder / "FormerTopOne.ini");
            file << "[Audio]\nMusicVolume=201\nEffectsVolume=150\n";
        }
        OptionSettings formerOne(folder / "FormerTopOne.ini", assets);
        Check(!formerOne.Load() && formerOne.Values().volumes == AudioVolumes{100, 200, 150},
              "201% reads as 200% and a value within the range stays.");
        {
            std::ofstream file(folder / "TextVolume.ini");
            file << "[Audio]\nMusicVolume=loud\nEffectsVolume=150\n";
        }
        OptionSettings text(folder / "TextVolume.ini", assets);
        Check(text.Load().has_value() && text.Values().volumes == AudioVolumes{100, 100, 150} &&
                  text.LoadWarning().value_or("").find("Audio.MusicVolume") != std::string::npos,
              "A volume that is not a number keeps its default with a warning; the other one is read.");
    }

    void TestVolumes(const std::filesystem::path &folder)
    {
        constexpr AudioVolumes half{50, 50, 100};
        Check(half.Music() == .25F && half.Effects() == .5F && AudioVolumes{}.Music() == 1,
              "Master scales music and effects linearly.");
        // Music and effects go to 200%; above 100% both are divided by the larger, so it plays at full.
        const auto gains = [](const AudioVolumes volumes, const float music, const float effects) {
            constexpr float Tolerance = 1e-6F;
            return std::abs(volumes.Music() - music) < Tolerance && std::abs(volumes.Effects() - effects) < Tolerance;
        };
        Check(gains({100, 100, 100}, 1, 1) && gains({100, 100, 99}, 1, .99F) && gains({100, 50, 50}, .5F, .5F),
              "Up to 100% each volume plays at its own percentage, as before.");
        Check(gains({100, 101, 100}, 1, 100.0F / 101) && gains({100, 200, 100}, 1, .5F),
              "Music above 100% plays at full and effects keep their ratio to it.");
        Check(gains({100, 100, 200}, .5F, 1) && gains({100, 75, 150}, .5F, 1) && gains({100, 200, 200}, 1, 1),
              "The larger of music and effects is the one at full.");
        Check(gains({50, 200, 100}, .5F, .25F) && gains({0, 200, 100}, 0, 0),
              "Master still scales both after the division.");
        Check(gains({100, 0, 0}, 0, 0) && gains({100, 0, 200}, 0, 1) && gains({100, 200, 0}, 1, 0),
              "A volume at 0% stays silent beside one above 100%.");
        const BuiltInAssets assets = InstallTestAssets();
        const auto settingsOwner = std::make_unique<OptionSettings>(folder / "Volumes.ini", assets); // On the heap, as the Canvas.
        OptionSettings &settings = *settingsOwner;
        std::string error;
        Check(!settings.Load() && settings.Values().volumes == AudioVolumes{}, "First-run volumes are all 100%.");
        AudioSystem audio;
        Check(Done(audio.Initialize({}, &CreateBackend, &CreateClip), error), "Initialize volume audio fixture.");
        TextCatalog texts{assets};
        // On the heap: the test's stack is near its limit (Debug borrow checks make the Canvas and panel larger).
        const auto canvasOwner = std::make_unique<Visual2DCanvas>();
        Visual2DCanvas &canvas = *canvasOwner;
        Visual2DInputRouter router;
        const auto skinsOwner = std::make_unique<SkinSetSelection>(assets);
        SkinSetSelection &skinSelection = *skinsOwner;
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        auto panelOwner = std::make_unique<OptionsPanel>(canvas, audio, texts, settings, skinSelection, theme);
        auto &panel = *panelOwner;
        panel.Toggle();
        panel.Update(.2);
        Section(panel, canvas, "Audio");
        // The sliders are the engine's, driven as a Scene drives them: the value follows the drag, the release saves.
        Visual2DKeyboardRouter keyboard;
        const auto drag = [&](Visual2DNode &slider, const std::vector<Point> &path) {
            Drive(panel, canvas, router, keyboard, path.front(), true, true);
            for (const Point at : path)
                Drive(panel, canvas, router, keyboard, at, true, false);
            Drive(panel, canvas, router, keyboard, path.back(), false, true);
            return SliderText(slider);
        };
        auto &track = FindNode(canvas.Root(), "Options.Volume.Music");
        Reveal(canvas, track);
        Check(SliderText(track) == L"100%", "Each volume shows its saved percentage.");
        // The music track runs 0..200%: a quarter of it is 50%.
        Drive(panel, canvas, router, keyboard, SliderPoint(track, .25F), true, true);
        Check(SliderText(track) == L"50%" && settings.Values().volumes.music == 100,
              "Dragging shows the new value but saves only on release.");
        for (const float ratio : {.5F, .1F, .75F})
            Drive(panel, canvas, router, keyboard, SliderPoint(track, ratio), true, false);
        Check(SliderText(track) == L"150%" && settings.Values().volumes.music == 100,
              "A drag through several values saves none of them.");
        const auto bounds = track.BoundsInCanvas();
        Drive(panel, canvas, router, keyboard, {bounds.x + bounds.width + 40, bounds.y}, true, false);
        Drive(panel, canvas, router, keyboard, {bounds.x + bounds.width + 40, bounds.y}, false, true);
        Check(SliderText(track) == L"200%" && settings.Values().volumes.music == 200,
              "A drag released past the end saves the 200% maximum.");
        Check(drag(track, {SliderPoint(track, .5F), {bounds.x - 60, bounds.y}}) == L"0%" &&
                  settings.Values().volumes.music == 0,
              "A drag past the start stops at 0% and saves it.");
        // Whole-pixel drags (one pixel a canvas unit at 1280x720, about 1.5% of the 0..200 track): the pixels either
        // side of 100% land on 100%, and a few pixels on keep their own value.
        const Point full = SliderPoint(track, 1.0F / 2);
        for (const float x : {std::floor(full.x), std::ceil(full.x)})
            Check(drag(track, {{x, full.y}}) == L"100%" && settings.Values().volumes.music == 100,
                  "A whole-pixel drag next to 100% lands on 100% exactly.");
        Check(drag(track, {{std::floor(full.x) + 4, full.y}}) != L"100%" && settings.Values().volumes.music > 100,
              "A drag a few pixels past 100% keeps its own value.");
        Check(drag(track, {SliderPoint(track, .25F)}) == L"50%" &&
                  settings.Values().volumes == AudioVolumes{100, 50, 100},
              "Releasing saves only the dragged volume.");
        auto &effectsTrack = FindNode(canvas.Root(), "Options.Volume.Effects");
        auto &masterTrack = FindNode(canvas.Root(), "Options.Volume.Master");
        Check(ui_kit::SliderOf(effectsTrack).Range().maximum == AudioVolumes::LevelMaximum &&
                  ui_kit::SliderOf(masterTrack).Range().maximum == AudioVolumes::MasterMaximum,
              "Music and effects go to 200%; the master stays at 100%.");
        Reveal(canvas, masterTrack);
        const auto masterBounds = masterTrack.BoundsInCanvas();
        Check(drag(masterTrack, {SliderPoint(masterTrack, .5F), {masterBounds.x + masterBounds.width + 40,
                                                                  masterBounds.y}}) == L"100%" &&
                  settings.Values().volumes.master == 100,
              "The master slider stops at 100%.");
        Reveal(canvas, effectsTrack);
        const auto effectsBounds = effectsTrack.BoundsInCanvas();
        Check(drag(effectsTrack, {SliderPoint(effectsTrack, .5F), {effectsBounds.x + effectsBounds.width + 40,
                                                                    effectsBounds.y}}) == L"200%" &&
                  settings.Values().volumes == AudioVolumes{100, 50, 200} &&
                  gains(settings.Values().volumes, .25F, 1),
              "Effects stop at 200%, play at full there, and music keeps its ratio to them.");
        Check(!settings.WriteFile(), "The exit writes the options.");
        OptionSettings restored(settings.Path(), assets);
        Check(!restored.Load() && restored.Values().volumes == AudioVolumes{100, 50, 200},
              "Volumes survive restart.");
        auto candidate = settings.Values();
        candidate.volumes.effects = 201;
        Check(settings.Save(candidate).has_value() && settings.Values().volumes.effects == 200,
              "Music and effects above 200% are rejected.");
        candidate = settings.Values();
        candidate.volumes.master = 101;
        Check(settings.Save(candidate).has_value() && settings.Values().volumes.master == 100,
              "A master volume above 100% is rejected.");
        {
            std::ofstream file(folder / "LoudVolume.ini");
            file << "[Audio]\nMasterVolume=80\nMusicVolume=200\nEffectsVolume=150\n";
        }
        OptionSettings loud(folder / "LoudVolume.ini", assets);
        Check(!loud.Load() && loud.Values().volumes == AudioVolumes{80, 200, 150} &&
                  gains(loud.Values().volumes, .8F, .6F),
              "Music and effects up to 200% are read from the file.");
        {
            std::ofstream file(folder / "TooLoudVolume.ini");
            file << "[Audio]\nMusicVolume=301\n";
        }
        OptionSettings tooLoud(folder / "TooLoudVolume.ini", assets);
        Check(tooLoud.Load().has_value() && tooLoud.Values().volumes == AudioVolumes{} &&
              tooLoud.LoadWarning().has_value(),
              "A music volume above even the former 300% keeps its default with a warning.");
        {
            std::ofstream file(folder / "BadVolume.ini");
            file << "[Audio]\nMasterVolume=-1\n";
        }
        OptionSettings invalid(folder / "BadVolume.ini", assets);
        Check(invalid.Load().has_value() && invalid.Values().volumes == AudioVolumes{} &&
              invalid.LoadWarning().has_value(),
              "A volume outside its range falls back to defaults with a warning.");

        // The key beam opacity slider (Display) shares the volume slider: 100% at first, saved on release.
        Section(panel, canvas, "Display");
        auto &beamTrack = FindNode(canvas.Root(), "Options.KeyBeamOpacity");
        Reveal(canvas, beamTrack);
        Check(settings.Values().keyBeamOpacity == 100 && SliderText(beamTrack) == L"100%",
              "The key beam starts fully opaque, as it always looked.");
        Drive(panel, canvas, router, keyboard, SliderPoint(beamTrack, .25F), true, true);
        Check(SliderText(beamTrack) == L"25%" && settings.Values().keyBeamOpacity == 100,
              "Dragging the key beam slider shows its value but saves only on release.");
        Drive(panel, canvas, router, keyboard, SliderPoint(beamTrack, .25F), false, true);
        Check(settings.Values().keyBeamOpacity == 25 && settings.Values().volumes == AudioVolumes{100, 50, 200},
              "Releasing saves only the key beam opacity.");
        Check(!settings.WriteFile(), "The exit writes the options.");
        OptionSettings restoredBeam(settings.Path(), assets);
        Check(!restoredBeam.Load() && restoredBeam.Values().keyBeamOpacity == 25,
              "The key beam opacity survives restart.");
        {
            std::ofstream file(folder / "BadBeam.ini");
            file << "[Display]\nKeyBeamOpacity=101\n";
        }
        // Background brightness is the next Display slider: 100% (the image as it is) by default.
        auto &brightnessTrack = FindNode(canvas.Root(), "Options.BackgroundBrightness");
        Check(settings.Values().backgroundBrightness == 100 && SliderText(brightnessTrack) == L"100%" &&
                  brightnessTrack.BoundsInCanvas().y < beamTrack.BoundsInCanvas().y, // +Y is up: the next field is lower.
              "Background brightness starts at 100% below the key beam opacity.");
        Reveal(canvas, brightnessTrack);
        Check(drag(brightnessTrack, {SliderPoint(brightnessTrack, .5F)}) == L"50%" &&
                  settings.Values().backgroundBrightness == 50 && settings.Values().keyBeamOpacity == 25,
              "Releasing the brightness slider saves only the background brightness.");
        // Closing the drawer (Ctrl+O) in a drag puts the value back at once and saves nothing.
        Drive(panel, canvas, router, keyboard, SliderPoint(brightnessTrack, .9F), true, true);
        const bool sliding = SliderText(brightnessTrack) == L"90%";
        panel.Toggle();
        const bool slidBack = SliderText(brightnessTrack) == L"50%";
        Drive(panel, canvas, router, keyboard, SliderPoint(brightnessTrack, .9F), false, true);
        Check(sliding && slidBack && settings.Values().backgroundBrightness == 50,
              "Closing the drawer in a slider drag puts the value back unsaved.");
        panel.Toggle();
        panel.Update(.2);
        Check(!settings.WriteFile(), "The exit writes the options.");
        OptionSettings restoredBrightness(settings.Path(), assets);
        Check(!restoredBrightness.Load() && restoredBrightness.Values().backgroundBrightness == 50,
              "The background brightness survives restart.");
        OptionSettings invalidBeam(folder / "BadBeam.ini", assets);
        Check(invalidBeam.Load().has_value() && invalidBeam.Values().keyBeamOpacity == 100,
              "A key beam opacity outside 0..100 falls back to defaults.");
        {
            std::ofstream file(folder / "NoBeam.ini");
            file << "[Display]\nWidth=1280\n";
        }
        OptionSettings missingBeam(folder / "NoBeam.ini", assets);
        Check(!missingBeam.Load() && missingBeam.Values().keyBeamOpacity == 100,
              "A file without the entry keeps the default key beam opacity.");
        Check(missingBeam.Values().renderRate == RenderRateMode::DisplayDouble,
              "A file without the entry renders at twice the display refresh rate.");
        {
            std::ofstream file(folder / "DisplayRate.ini");
            file << "[Display]\nRenderRate=display\n";
        }
        OptionSettings displayRate(folder / "DisplayRate.ini", assets);
        Check(!displayRate.Load() && displayRate.Values().renderRate == RenderRateMode::Display,
              "An existing Option.ini keeps its frame limit; the 2x default is for a new install only.");
        auto dimmer = displayRate.Values();
        dimmer.backgroundBrightness = 40;
        OptionSettings rereadRate(folder / "DisplayRate.ini", assets);
        Check(!displayRate.Save(dimmer) && !displayRate.WriteFile(), "Another option is saved.");
        Check(!rereadRate.Load() && rereadRate.Values().renderRate == RenderRateMode::Display,
              "Saving another option keeps the existing frame limit.");
        {
            std::ofstream file(folder / "UnlimitedRate.ini");
            file << "[Display]\nRenderRate=unlimited\n";
        }
        OptionSettings unlimitedRate(folder / "UnlimitedRate.ini", assets);
        Check(!unlimitedRate.Load() && unlimitedRate.Values().renderRate == RenderRateMode::Unlimited,
              "The unlimited frame limit is read from the file.");
        {
            std::ofstream file(folder / "BadRate.ini");
            file << "[Display]\nRenderRate=triple\n";
        }
        Check(missingBeam.Values().windowMode == WindowMode::Windowed,
              "A file without the entry starts as a framed window.");
        {
            std::ofstream file(folder / "BadWindowMode.ini");
            file << "[Display]\nWindowMode=fullscreen\n";
        }
        OptionSettings invalidWindowMode(folder / "BadWindowMode.ini", assets);
        Check(invalidWindowMode.Load().has_value() && invalidWindowMode.Values().windowMode == WindowMode::Windowed,
              "An unknown window mode falls back to defaults.");
        Check(!missingBeam.Values().windowPosition.has_value(),
              "A file without the entries keeps the default window placement.");
        {
            std::ofstream file(folder / "Position.ini");
            file << "[Display]\nWindowX=-20\nWindowY=35\n";
        }
        OptionSettings positioned(folder / "Position.ini", assets);
        Check(!positioned.Load() && positioned.Values().windowPosition == WindowPosition{-20, 35},
              "The saved window position is read from the file.");
        {
            std::ofstream file(folder / "BadPosition.ini");
            file << "[Display]\nWindowX=left\n";
        }
        OptionSettings invalidPosition(folder / "BadPosition.ini", assets);
        Check(invalidPosition.Load().has_value() && !invalidPosition.Values().windowPosition.has_value(),
              "A window position that is not a number falls back to defaults.");
        OptionSettings invalidRate(folder / "BadRate.ini", assets);
        Check(invalidRate.Load().has_value() && invalidRate.Values().renderRate == RenderRateMode::DisplayDouble,
              "An unknown frame limit falls back to defaults.");
        panelOwner.reset();
    }
}

int main()
{
    ReportTestFailuresWithoutWindows();
    const auto folder = std::filesystem::temp_directory_path() /
        (L"YOUMUOptionsTest-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count()));
    try
    {
        std::filesystem::create_directory(folder);
        TestModePresentationRegistry();
        TestModeNoteColors();
        TestInvalidOptionFallback(folder);
        TestModeEntries(folder / "Modes.ini");
        TestOptions(folder);
        TestExtraOptions(folder);
        TestDeviceBufferOptions(folder);
        TestDeviceBufferLists(folder);
        TestAudioDeviceHold();
        TestStepsAtShutdown(folder);
        TestSectionsAndJapanese(folder);
        TestTaikoStyle(folder);
        TestVisualCategory(folder);
        TestVolumes(folder);
        TestSongFolderOptions(folder);
        TestSongFolderListSize(folder);
        TestFormerTopVolumes(folder);
        TestOptionsWrittenAtExit(folder);
        TestAltWheelVolume();
        TestTooltipHints();
        TestAlert();
        TestNameDialog();
        TestActualAudio();
        std::filesystem::remove_all(folder);
        std::cout << "Options panel and persistence tests passed.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        SetFileAttributesW((folder / L"Option.ini").c_str(), FILE_ATTRIBUTE_NORMAL);
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
        std::cerr << error.what() << '\n';
        return 1;
    }
}

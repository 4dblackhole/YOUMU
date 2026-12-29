// Screen capture tool, not a pass/fail test. It draws one screen of the game in a hidden window with the real renderer
// and writes that frame as a PNG with the engine's frame saving (RenderContext::SaveImageFile, the code F12 uses). No
// mouse or keyboard input is sent and no window comes to the front: the screen is driven with actions, as the
// Presentation tests drive theirs.
//
//   ScreenCapture.exe --screen options-general|options-audio|options-taiko --options <Option.ini> --out <picture.png> [--open <list>]
//   ScreenCapture.exe --screen hp-gauge|hp-result|hp-result-easy|hp-result-failed|hp-lamps --out <picture.png>
//
// --screen   options-general, options-audio, options-taiko: the options drawer, open on that section.
//            hp-...: the HP gauge screens (ScreenCaptureHp.h); they need no Option.ini.
// --options  the Option.ini the screen is made from. It is read and never written. The audio system starts on its
//            middleware, output and buffer, as the game's does, on the real device; nothing is played.
// --out      the PNG to write. A picture that is there already is replaced.
// --open     a list of the screen to show open, by its node name (Options.Output.Combo). A press and a release at its
//            middle go to the tool's own pointer router, as the Presentation tests open one; nothing is chosen.
#include "App/AudioMiddleware.h"
#include "App/OptionSettings.h"
#include "App/SkinSetSelection.h"
#include "PhantomCore.h"
#include "Presentation/NodeParts.h"
#include "Presentation/OptionsPanel.h"
#include "Presentation/UiFonts.h"
#include "Presentation/UiTheme.h"
#include "ScreenCaptureHp.h"
#include "TestAssets.h"
#include "Texts/TextCatalog.h"

#include <Windows.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace PhantomCore;

namespace
{
    constexpr std::uint32_t Width = 1280, Height = 720;
    // The frame that is saved is drawn this long after the start: images are read on worker threads, and what the
    // audio output tells of itself (its latency) takes a moment to settle.
    constexpr double SettleSeconds = 2.0;
    constexpr double TimeoutSeconds = 30.0;
    // Longer than the drawer's slide, so one update shows it fully open.
    constexpr double OpenSeconds = 1.0;
    // When --open's list is opened: the rows are laid out by then, and the picture is taken well after.
    constexpr double OpenListSeconds = 1.0;
    // The options drawer's screens: the name asked for and the rail button of the section it opens on.
    struct OptionsScreen
    {
        std::string_view name, railButton;
    };
    constexpr std::array OptionsScreens{OptionsScreen{"options-general", "Options.Rail.General"},
                                        OptionsScreen{"options-audio", "Options.Rail.Audio"},
                                        OptionsScreen{"options-taiko", "Options.Rail.Taiko"}};
    [[nodiscard]] const OptionsScreen *FindOptionsScreen(const std::string_view name)
    {
        const auto found = std::ranges::find(OptionsScreens, name, &OptionsScreen::name);
        return found != OptionsScreens.end() ? &*found : nullptr;
    }

    struct Request
    {
        std::string screen;
        std::filesystem::path options;
        std::filesystem::path out;
        // The node name of a list to show open; empty: none.
        std::string open;
    };

    using Outcome = CaptureOutcome;

    [[nodiscard]] Visual2DNode *Find(Visual2DNode &root, const std::string_view name)
    {
        if (root.Name() == name)
            return &root;
        for (const auto &child : root.Children())
            if (Visual2DNode *const found = Find(*child, name))
                return found;
        return nullptr;
    }

    class CaptureClient final : public IGameClient
    {
      public:
        CaptureClient(const Request &request, Outcome &outcome)
            : request_(request), outcome_(outcome), settings_(request.options, assets_)
        {
            // What the file has that cannot be used is told: the picture then shows defaults in its place.
            if (const auto warning = settings_.Load())
                std::printf("Option.ini: %s\n", warning->c_str());
        }

        EngineConfig GetEngineConfig() const override
        {
            EngineConfig config;
            config.windowTitle = L"YOUMU.ScreenCapture";
            config.showWindow = false;
            config.windowWidth = Width;
            config.windowHeight = Height;
            // A hidden window is behind every other one; the capture must not wait for the background rate.
            config.backgroundRenderRateHz = std::nullopt;
            // The audio system as the game starts it (YOUMUGame::ConfigureEngine).
            const OptionValues &values = settings_.Values();
            const AudioMiddlewareChoice &middleware = ChoiceOf(values.audioMiddleware);
            config.audioBackendFactory = middleware.backend;
            config.audioClipBackendFactory = middleware.clips;
            config.audio.preferredBackend = values.audioOutput;
            config.audio.dspBufferLength = values.BufferLengthOf(middleware.value);
            return config;
        }

        void Initialize(const EngineServices &services) override
        {
            visuals_.Initialize(services.visual2DRendering, {Width, Height});
            texts_.SetLanguage(settings_.Values().language);
            // The saved Strict clock sync, as the game turns it on at start.
            const bool corrects = settings_.Values().strictClockSync && services.audio.SupportsClockCorrection();
            if (corrects)
                static_cast<void>(services.audio.SetClockCorrection(true));
            ScreenCanvasSettings screen;
            screen.referenceSize = {static_cast<float>(Width), static_cast<float>(Height)};
            screen.visible = true;
            canvas_ = visuals_.CreateOwnedCanvas(screen);
            auto &canvas = ui_node::RequireCanvas(canvas_);
            panel_.emplace(canvas, services.audio, texts_, settings_, skin_, theme_, services.windowControl, &visuals_);
            panel_->Toggle();
            panel_->Update(OpenSeconds);
            const OptionsScreen *const screenAsked = FindOptionsScreen(request_.screen);
            Visual2DNode *const section = screenAsked != nullptr ? Find(canvas.Root(), screenAsked->railButton) : nullptr;
            if (section == nullptr)
                throw std::runtime_error("The options drawer has no such section.");
            Action click;
            click.change = Action::Clicked{};
            click.source = section->Id();
            static_cast<void>(panel_->ProcessAction(click));
        }

        bool Update(const UpdateContext &context) override
        {
            panel_->Update(context.deltaSeconds);
            if (context.totalSeconds >= OpenListSeconds && !OpenList())
                return false;
            settled_ = context.totalSeconds >= SettleSeconds;
            if (save_ != nullptr && save_->Finished())
            {
                const ImageFileResult &result = save_->Result();
                outcome_.saved = result.outcome == ImageFileOutcome::Saved;
                if (!outcome_.saved)
                    outcome_.failure = "the frame was not saved (" + std::string(result.step) + ", code " + std::to_string(result.errorCode) + ")";
                return false;
            }
            if (context.totalSeconds > TimeoutSeconds)
            {
                outcome_.failure = "no frame was saved in time";
                return false;
            }
            return true;
        }

        void Render(const RenderContext &context) override
        {
            visuals_.Render(context);
            if (settled_ && save_ == nullptr)
                save_ = context.SaveImageFile(request_.out);
        }

        void OnResize(const std::uint32_t width, const std::uint32_t height) override { visuals_.OnResize(width, height); }

        void Shutdown() noexcept override
        {
            panel_.reset();
            canvas_ = {};
            visuals_.Shutdown();
        }

      private:
        // Opens --open's list, once. False when the screen has no such node; the outcome then says so.
        [[nodiscard]] bool OpenList()
        {
            if (request_.open.empty() || listOpened_)
                return true;
            listOpened_ = true;
            auto &canvas = ui_node::RequireCanvas(canvas_);
            Visual2DNode *const list = Find(canvas.Root(), request_.open);
            if (list == nullptr)
            {
                outcome_.failure = "the screen has no node named " + request_.open;
                return false;
            }
            const auto bounds = list->BoundsInCanvas();
            PointerInput pointer;
            pointer.position = {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
            pointer.leftButtonDown = pointer.leftButtonPressed = true;
            router_.Process(canvas, pointer);
            pointer.leftButtonDown = pointer.leftButtonPressed = false;
            pointer.leftButtonReleased = true;
            router_.Process(canvas, pointer);
            // Opening a list chooses nothing; what the press told is not the drawer's to act on.
            static_cast<void>(canvas.TakeActions());
            return true;
        }

        const Request &request_;
        Outcome &outcome_;
        // The tool's own assets, fonts, theme, texts, skin and options, lent to the drawer; declared before it.
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        TextCatalog texts_{assets_};
        SkinSetSelection skin_{assets_};
        OptionSettings settings_;
        ScreenVisual2DManager visuals_;
        ScreenCanvasHandle canvas_;
        std::optional<OptionsPanel> panel_;
        // Shared with the engine's writer thread (RenderContext::SaveImageFile).
        std::shared_ptr<const ImageFileSave> save_;
        // The tool's own pointer router, for --open only; no pointer of the desktop reaches it.
        Visual2DInputRouter router_;
        bool listOpened_{};
        bool settled_{};
    };

    [[nodiscard]] std::optional<Request> ParseRequest(const int argc, char **argv)
    {
        Request request;
        for (int index = 1; index + 1 < argc; index += 2)
        {
            const std::string_view name = argv[index];
            if (name == "--screen")
                request.screen = argv[index + 1];
            else if (name == "--options")
                request.options = argv[index + 1];
            else if (name == "--out")
                request.out = argv[index + 1];
            else if (name == "--open")
                request.open = argv[index + 1];
            else
                return std::nullopt;
        }
        // The options drawer is made from an Option.ini; the HP screens need none.
        const bool needsOptions = FindOptionsScreen(request.screen) != nullptr;
        if (request.out.empty() || request.options.empty() == needsOptions)
            return std::nullopt;
        return request;
    }
} // namespace

int main(const int argc, char **argv)
{
    const std::optional<Request> request = ParseRequest(argc, argv);
    if (!request)
    {
        std::fputs("ScreenCapture.exe --screen options-general|options-audio|options-taiko --options <Option.ini> --out <picture.png> [--open <list>]\n"
                   "ScreenCapture.exe --screen hp-gauge|hp-result|hp-result-easy|hp-result-failed|hp-lamps --out <picture.png>\n",
                   stderr);
        return 2;
    }
    try
    {
        std::error_code ignored;
        std::filesystem::create_directories(std::filesystem::absolute(request->out).parent_path(), ignored);
        // The engine does not write over a file.
        std::filesystem::remove(request->out, ignored);
        Outcome outcome;
        std::unique_ptr<IGameClient> client = MakeHpCapture(request->screen, request->out, outcome);
        if (client == nullptr && FindOptionsScreen(request->screen) == nullptr)
        {
            std::fprintf(stderr, "No such screen: %s\n", request->screen.c_str());
            return 2;
        }
        if (client == nullptr)
            client = std::make_unique<CaptureClient>(*request, outcome);
        const int result = Run(std::move(client));
        if (result != 0 || !outcome.saved)
        {
            std::fprintf(stderr, "No picture: %s (run result %d).\n", outcome.failure.c_str(), result);
            return 1;
        }
        std::printf("Saved %s\n", request->out.string().c_str());
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "No picture: %s\n", error.what());
        return 1;
    }
}

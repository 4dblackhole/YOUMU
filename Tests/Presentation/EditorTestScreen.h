#pragma once

// The whole editor view on one Canvas without a window, for tests that press and type as a user does, and a song folder
// a new difficulty is written into.

#include "CanvasQueries.h"
#include "DrawPacketQueries.h"
#include "EditorScene/Submodules/EditorView.h"
#include "EditorScene/Submodules/EditorVisual.h"
#include "EditorTestInput.h"
#include "Parsing/ChartParser.h"
#include "QuietTextHost.h"
#include "ScopedTestFolder.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// Every image reads as a small one.
class IconRenderer final : public PhantomCore::Visual2DRenderSystem
{
  public:
    std::variant<PhantomCore::ImageHandle, std::string> LoadImageFile(const std::filesystem::path &,
                                                                      PhantomCore::ImageFit) override
    {
        return PhantomCore::ImageHandle{++loaded_};
    }
    std::optional<PhantomCore::Size> GetImageSize(PhantomCore::ImageHandle) const noexcept override
    {
        return PhantomCore::Size{48, 48};
    }
    void SubmitScreen(const PhantomCore::Visual2DCanvas &, const PhantomCore::RenderContext &, PhantomCore::Point,
                      std::uint32_t) override
    {
    }
    void SubmitPlane(const PhantomCore::Visual2DCanvas &, const PhantomCore::RenderContext &,
                     const PhantomCore::Float4x4 &, PhantomCore::Size, const PhantomCore::Float4x4 &) override
    {
    }
    std::variant<PhantomCore::RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t,
                                                                                               std::uint32_t) override
    {
        return {};
    }
    void RenderToTexture(const PhantomCore::Visual2DCanvas &, const PhantomCore::RenderTargetTextureHandle &,
                         const PhantomCore::RenderContext &) override
    {
    }
    // How many image files were read (an image no lease held any more is read again when leased).
    [[nodiscard]] std::uint64_t Loaded() const noexcept { return loaded_; }

  private:
    std::uint64_t loaded_{};
};

// The editor's screen on the Metadata tab, 1280x720 shown in 1280x720, driven one Update at a time as a user does.
class EditorTestScreen
{
  public:
    EditorTestScreen(const PhantomCore::EngineServices &services, TextCatalog &texts,
                     std::unique_ptr<EditorWorkspace> state, const SkinSetSelection &skin, const UiTheme &theme)
        : state_(std::move(state)), services_(services)
    {
        visuals_.Initialize(renderer_, {1280, 720});
        view_ = std::make_unique<EditorView>(visuals_, *state_, texts, skin, theme, workers_);
        view_->Initialize({services.meshRendering, services.textRendering, renderer_, services.audio, window_, nullptr,
                           nullptr, &host_});
        state_->SelectTab(EditorTab::Metadata);
        Frame();
        for (PhantomCore::ScreenCanvasId id = 1; canvas_ == nullptr && id <= MaximumTestCanvasId; ++id)
            canvas_ = visuals_.FindCanvas(id);
        Require(canvas_ != nullptr, "The editor has its screen.");
    }
    ~EditorTestScreen()
    {
        view_->Shutdown();
    }
    EditorTestScreen(const EditorTestScreen &) = delete;
    EditorTestScreen &operator=(const EditorTestScreen &) = delete;

    // One Update of the view with the input given to it, which is then empty again.
    void Frame()
    {
        left_ = view_->Update({0, 0, 1, input_, *services_.audio, {}}) || left_;
        view_->Advance(0);
        PhantomCore::InputStateTestAccess::Reset(input_);
    }
    // The draw the game makes after an Update: the Canvas's draw list (the renderer draws nothing).
    void Render()
    {
        visuals_.Render({});
    }
    // Seconds go by: the Canvas's controls and notices move on (Frame alone leaves them as they are).
    void Pass(const double seconds)
    {
        canvas_->Update(seconds);
        Frame();
    }
    void Press(const PhantomCore::Visual2DNode &node)
    {
        const PhantomCore::Rect at = node.BoundsInCanvas();
        const PhantomCore::Size logical = canvas_->LogicalSize();
        const int x = static_cast<int>(at.x + at.width * .5F + logical.width * .5F);
        const int y = static_cast<int>(logical.height * .5F - at.y - at.height * .5F);
        PhantomCore::InputStateTestAccess::Click(input_, x, y);
        Frame();
        PhantomCore::InputStateTestAccess::Release(input_, x, y);
        Frame();
        Frame();
    }
    // The window takes another client size; the next points are in it.
    void Resize(const int width, const int height)
    {
        const PhantomCore::WindowResolution size{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)};
        Require(window_.SetClientSize(size), "The window takes its size.");
        visuals_.OnResize(size.width, size.height);
        view_->Resize();
        Frame();
    }
    // A press where the point of the 1280x720 screen is, counted from its top-left corner.
    void PressAt(const int x, const int y)
    {
        PhantomCore::InputStateTestAccess::Click(input_, x, y);
        Frame();
        PhantomCore::InputStateTestAccess::Release(input_, x, y);
        Frame();
    }
    // A drag by the point of the 1280x720 screen: Down presses there, each Hold is a frame with the button still down
    // over its point, and Up lets the button go.
    void Down(const int x, const int y)
    {
        PhantomCore::InputStateTestAccess::Click(input_, x, y);
        Frame();
    }
    void Hold(const int x, const int y)
    {
        PhantomCore::InputStateTestAccess::Hold(input_, x, y);
        Frame();
    }
    void Up(const int x, const int y)
    {
        PhantomCore::InputStateTestAccess::Release(input_, x, y);
        Frame();
    }
    void Chord(const std::uint16_t modifier, const std::uint16_t key)
    {
        PhantomCore::InputStateTestAccess::Chord(input_, modifier, key);
        Frame();
    }
    void Key(const std::uint16_t key)
    {
        PhantomCore::InputStateTestAccess::EditKey(input_, key);
        Frame();
        Frame();
    }
    void Wheel(const PhantomCore::Visual2DNode &over, const float turn)
    {
        const PhantomCore::Rect at = over.BoundsInCanvas();
        const PhantomCore::Size logical = canvas_->LogicalSize();
        PhantomCore::InputStateTestAccess::Wheel(input_, turn);
        PhantomCore::InputStateTestAccess::Move(input_, static_cast<int>(at.x + at.width * .5F + logical.width * .5F),
                                                static_cast<int>(logical.height * .5F - at.y - at.height * .5F));
        Frame();
    }

    [[nodiscard]] const PhantomCore::Visual2DNode &Node(const std::string_view name) const
    {
        const auto *found = FindNamedNode(canvas_->Root(), name);
        Require(found != nullptr, std::string(name) + " is on the screen.");
        return *found;
    }
    // The editor's buttons of that caption.
    [[nodiscard]] std::vector<const PhantomCore::Visual2DNode *> Buttons(const std::wstring_view caption) const
    {
        std::vector<const PhantomCore::Visual2DNode *> found;
        for (std::vector<const PhantomCore::Visual2DNode *> stack{&canvas_->Root()}; !stack.empty();)
        {
            const PhantomCore::Visual2DNode *node = stack.back();
            stack.pop_back();
            const auto *label =
                node->Name() == "Button" ? node->GetComponent<PhantomCore::TextVisualComponent>() : nullptr;
            if (label != nullptr && label->Text() == caption)
                found.push_back(node);
            for (const auto &child : node->Children())
                stack.push_back(child.get());
        }
        return found;
    }
    // What the editor's drawing (its EditorVisual parts: graphs, chips, list cells) draws.
    [[nodiscard]] std::vector<PhantomCore::DrawPacket> Packets() const
    {
        std::vector<PhantomCore::DrawPacket> packets;
        for (std::vector<const PhantomCore::Visual2DNode *> stack{&canvas_->Root()}; !stack.empty();)
        {
            const PhantomCore::Visual2DNode *node = stack.back();
            stack.pop_back();
            if (const auto *visual = node->GetComponent<EditorVisual>())
                visual->AppendDrawPackets(packets);
            for (const auto &child : node->Children())
                stack.push_back(child.get());
        }
        return packets;
    }
    // Whether that drawing has a text reading `text`.
    [[nodiscard]] bool DrawsText(const std::wstring_view text) const
    {
        return std::ranges::any_of(Packets(), [text](const PhantomCore::DrawPacket &packet) {
            const auto *drawn = PacketText(packet);
            return drawn != nullptr && drawn->value == text;
        });
    }
    // The editor's button of that caption.
    [[nodiscard]] const PhantomCore::Visual2DNode &Button(const std::wstring_view caption) const
    {
        const auto found = Buttons(caption);
        if (found.empty())
            throw std::runtime_error("The editor has its button.");
        return *found.front();
    }
    [[nodiscard]] EditorView &View() noexcept
    {
        return *view_;
    }
    [[nodiscard]] const PatternDocument &Pattern() const
    {
        return state_->Document().Pattern();
    }
    [[nodiscard]] EditorWorkspace &State() noexcept
    {
        return *state_;
    }
    // How many image files the screen's renderer read.
    [[nodiscard]] std::uint64_t ImageLoads() const noexcept { return renderer_.Loaded(); }
    [[nodiscard]] bool Left() const noexcept
    {
        return left_;
    }
    [[nodiscard]] std::size_t Leases() const noexcept
    {
        return visuals_.LiveLeases();
    }
    [[nodiscard]] std::size_t NodeCount() const
    {
        std::size_t count = 0;
        for (std::vector<const PhantomCore::Visual2DNode *> stack{&canvas_->Root()}; !stack.empty(); ++count)
        {
            const PhantomCore::Visual2DNode *node = stack.back();
            stack.pop_back();
            for (const auto &child : node->Children())
                stack.push_back(child.get());
        }
        return count;
    }

  private:
    static void Require(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error(message);
    }

    std::unique_ptr<EditorWorkspace> state_;
    PhantomCore::EngineServices services_;
    IconRenderer renderer_;
    PhantomCore::ScreenVisual2DManager visuals_;
    PhantomCore::FixedWindowSize window_{{1280, 720}};
    QuietTextHost host_;
    PhantomCore::InputState input_;
    ChartLoadWorkers workers_; // Before the view, which borrows them.
    std::unique_ptr<EditorView> view_;
    PhantomCore::Visual2DCanvas *canvas_{}; // visuals_'s, the view's one Canvas.
    bool left_{};
};

// A song folder with a YMM and no chart, and the request that starts a new difficulty in it.
class NewDifficultyFolder final
{
  public:
    explicit NewDifficultyFolder(const std::wstring &name)
        : folder_(std::filesystem::temp_directory_path() / L"youmu-editor-screen", name)
    {
        namespace fs = std::filesystem;
        const auto song = folder_.Path() / L"Artist - Song";
        const auto music = song / L"Music/song.ymm";
        fs::create_directories(music.parent_path());
        std::ofstream(music, std::ios::binary) << "Version: 1\nFile: sample.wav\nMusic Name 1: Test\nArtist 1: Test\n";
        std::ofstream(song / L"Music/sample.wav", std::ios::binary) << "fixture";
        const auto parsed = ChartParser{}.ParseMusicFile(music);
        if (!parsed.Succeeded())
            throw std::runtime_error("The fixture's YMM parses.");
        request_.mode = "Taiko";
        request_.songsRoot = folder_.Path();
        request_.musicPath = song / L"Music/sample.wav";
        request_.editorNewDifficulty =
            std::make_shared<const SongCatalogEntry>(SongCatalogEntry{music, *request_.musicPath, parsed.document, {}});
    }
    // The editor's state on the new difficulty, named name.
    [[nodiscard]] std::unique_ptr<EditorWorkspace> Open(const SkinSetSelection &skin, const std::string &name) const
    {
        auto state = std::make_unique<EditorWorkspace>(skin, request_);
        state->Initialize();
        auto pattern = state->Document().Pattern();
        pattern.name = name;
        if (state->Replace(std::move(pattern), state->Document().Effects()))
            throw std::runtime_error("The draft takes its name.");
        return state;
    }

  private:
    ScopedTestFolder folder_;
    GameplayLaunchRequest request_;
};

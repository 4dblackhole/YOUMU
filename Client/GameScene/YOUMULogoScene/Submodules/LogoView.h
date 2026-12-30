#pragma once

#include "PhantomCore.h"
#include "Presentation/LiveWindow.h"
#include "Presentation/OptionsPanel.h"
#include "Presentation/UiKit.h"
#include "Texts/TextCatalog.h"
#include "TitlePlayerView.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <variant>

// What a chosen menu item asks the title Scene to do. Preferences opens in the view itself.
struct LogoMenuCommand final
{
    struct StartGame {};
    struct OpenEditor {};
    struct Quit {};
    using Any = std::variant<StartGame, OpenEditor, Quit>;
};
// One frame's intents: a chosen menu item and/or a music player command.
struct LogoCommand
{
    std::optional<LogoMenuCommand::Any> menu;
    std::optional<TitlePlayerCommand::Any> player;
};

// Presents the YOUMU title screen: a sky with drifting feathers, the music player and the main menu.
// One Canvas tree owns the mouse/keyboard menu, its selection cursor and the player's controls.
class LogoView final
{
  public:
    // skin, theme: the game client's, which outlive every Scene; the options panel changes the skin.
    LogoView(PhantomCore::ScreenVisual2DManager &screenVisuals, TextCatalog &texts, OptionSettings &options,
             SkinSetSelection &skin, const UiTheme &theme) noexcept;
    // player_ is declared before the Canvas handle (its art lease outlives the Canvas), so a view destroyed without
    // Shutdown (an early exit) still forgets the player's nodes first.
    ~LogoView() { Shutdown(); }
    LogoView(const LogoView &) = delete;
    LogoView &operator=(const LogoView &) = delete;

    void Initialize(const PhantomCore::EngineServices &services);
    void BeginScene();
    void EndScene() noexcept;
    // Shows the shared song library's current song; call before Update each frame.
    void SetPlayer(const TitlePlayerDisplay &display);
    // The Songs folders the last scan did not find, for the options drawer's list.
    void ShowMissingSongsFolders(std::span<const std::filesystem::path> folders);
    LogoCommand Update(const PhantomCore::InputState &rawInput, double deltaSeconds);
    void OnResize(std::uint32_t width, std::uint32_t height);
    void Shutdown() noexcept;

  private:
    LogoCommand command_;
    void ApplyTexts();
    void UpdateLayout();
    // The board follows the options drawer's slide (OptionsPanel::ScreenShift).
    void ShiftBoard();
    void LayoutMenu();
    void AnimateFeathers(double deltaSeconds);
    void RefreshSkinImages();
    void ProcessPointer(const PhantomCore::InputState &input, double deltaSeconds);
    void UpdateSelectionFromPointer(const PhantomCore::InputState &input);
    void HandleKeyboard(const PhantomCore::InputState &input);
    void HandlePlayerKeyboard(const PhantomCore::InputState &input);
    [[nodiscard]] bool ApplyMenuActions();
    // One action that is not the options drawer's: the menu, the options item or the player.
    [[nodiscard]] bool ApplyMenuAction(const PhantomCore::Action &action);
    // An action of the options drawer's controls, applied with the skin and texts it changes; false for another.
    bool ApplyOptionsAction(const PhantomCore::Action &action);
    void SetSelectedMenuItem(std::size_t index);
    void ActivateMenuItem(std::size_t index);
    [[nodiscard]] static bool HasPointerActivity(const PhantomCore::InputState &input) noexcept;
    [[nodiscard]] static std::int64_t LatestPointerTimestamp(
        const PhantomCore::InputState &input) noexcept;

    LiveWindow window_;
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> screenVisuals_;
    // Borrowed from YOUMUGame through the title Scene; YOUMUGame outlives its Scenes (the engine's Shutdown
    // destroys them before it).
    PhantomCore::Borrowed<TextCatalog> texts_;
    PhantomCore::Borrowed<OptionSettings> settings_; // The same.
    // The game client's; it outlives the view (see the constructor). Options changes it.
    PhantomCore::Borrowed<SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiTheme> theme_;         // The same.
    std::uint64_t textRevision_{};
    // The skin revision the images were applied for; empty until they are applied to the current Canvas.
    std::optional<std::uint64_t> skinRevision_;
    // Holds the album art's lease, which the art sprite on canvasHandle_'s Canvas draws: declared before the Canvas
    // handle, so the Canvas goes first (Shutdown also resets the player, which takes the art off the sprite, first).
    TitlePlayerView player_;
    // The sky, feather and selection cursor images (RefreshSkinImages); Shutdown ends them after the Canvas.
    struct SkinImages
    {
        PhantomCore::ImageLease background, feather, cursor;
    };
    SkinImages skinImages_;
    PhantomCore::ScreenCanvasHandle canvasHandle_;
    PhantomCore::Visual2DInputRouter inputRouter_;
    // The keyboard focus: an open drop-down list of the options drawer takes it.
    PhantomCore::Visual2DKeyboardRouter keyboard_;
    PhantomCore::KeyboardResult keys_; // What the router took this Update, for the options drawer.
    // EngineServices::textInput, borrowed from Initialize until Shutdown; null without a window.
    PhantomCore::Borrowed<PhantomCore::ITextInputHost> textInput_;
    std::optional<PhantomCore::Point> canvasPointer_;
    static constexpr std::size_t MenuItems = 4;
    // The Canvas of canvasHandle_ and its nodes, which it owns: from Initialize until Shutdown.
    struct Nodes
    {
        using NodeRef = std::reference_wrapper<PhantomCore::Visual2DNode>;
        PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> board;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> background;
        std::array<NodeRef, 7> feathers;
        std::array<NodeRef, 4> letterbox;
        std::array<NodeRef, MenuItems> menuButtons;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> selectionCursor;

        // The menu item the node is, if it is one.
        [[nodiscard]] std::optional<std::size_t> MenuItemOf(PhantomCore::NodeId id) const noexcept;
    };
    [[nodiscard]] Nodes CreateNodes(PhantomCore::Visual2DCanvas &canvas) const;
    std::optional<Nodes> nodes_;
    double featherSeconds_{};
    std::size_t selectedMenuIndex_{};
    // Popups on the Canvas, also from Initialize until Shutdown.
    std::optional<OptionsPanel> options_;
    std::optional<PhantomCore::Tooltip> tooltip_;
};

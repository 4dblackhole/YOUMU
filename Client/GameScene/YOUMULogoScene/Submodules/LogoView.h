#pragma once

#include "PhantomCore.h"
#include "Presentation/OptionsPanel.h"
#include "Presentation/UiDropdown.h"
#include "Presentation/UiTooltip.h"
#include "Texts/TextCatalog.h"
#include "TitlePlayerView.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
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
    // skin, fonts: the game client's, which outlive every Scene; the options panel changes the skin.
    LogoView(PhantomCore::ScreenVisual2DManager &screenVisuals, TextCatalog &texts, OptionSettings &options,
             SkinSetSelection &skin, const UiFonts &fonts) noexcept;

    void Initialize(const PhantomCore::EngineServices &services);
    void BeginScene();
    void EndScene() noexcept;
    // Shows the shared song library's current song; call before Update each frame.
    void SetPlayer(const TitlePlayerDisplay &display);
    LogoCommand Update(const PhantomCore::InputState &input, double deltaSeconds);
    void OnResize(std::uint32_t width, std::uint32_t height);
    void Shutdown() noexcept;

  private:
    LogoCommand command_;
    void CreateSky();
    void CreateMenu();
    void ApplyTexts();
    void UpdateLayout();
    void LayoutMenu();
    void AnimateFeathers(double deltaSeconds);
    void RefreshSkinImages();
    void ProcessPointer(const PhantomCore::InputState &input);
    void UpdateSelectionFromPointer(const PhantomCore::InputState &input);
    void HandleKeyboard(const PhantomCore::InputState &input);
    void HandlePlayerKeyboard(const PhantomCore::InputState &input);
    [[nodiscard]] bool ApplyMenuActions();
    void SetSelectedMenuItem(std::size_t index);
    void ActivateMenuItem(std::size_t index);
    [[nodiscard]] static bool HasPointerActivity(const PhantomCore::InputState &input) noexcept;
    [[nodiscard]] static std::int64_t LatestPointerTimestamp(
        const PhantomCore::InputState &input) noexcept;

    std::uint32_t width_{1280};
    std::uint32_t height_{720};
    PhantomCore::ScreenVisual2DManager &screenVisuals_;
    // Borrowed from YOUMUGame through the title Scene; YOUMUGame outlives its Scenes (the engine's Shutdown
    // destroys them before it).
    TextCatalog &texts_;
    const SkinSetSelection &skin_; // The game client's; it outlives the view (see the constructor).
    const UiFonts &fonts_;         // The same.
    OptionsPanel options_;
    UiTooltip tooltip_;
    std::uint64_t textRevision_{};
    // The skin revision the images were applied for; empty until they are applied to the current Canvas.
    std::optional<std::uint64_t> skinRevision_;
    PhantomCore::ScreenCanvasHandle canvasHandle_;
    // canvasHandle_ owns the Canvas and every node below (player_'s too); Shutdown forgets them before releasing it.
    PhantomCore::Visual2DCanvas *canvas_{};
    PhantomCore::Visual2DInputRouter inputRouter_;
    std::optional<PhantomCore::Point> canvasPointer_;
    PhantomCore::Visual2DNode *board_{};
    PhantomCore::Visual2DNode *background_{};
    std::array<PhantomCore::Visual2DNode *, 7> feathers_{};
    std::array<PhantomCore::Visual2DNode *, 4> letterbox_{};
    double featherSeconds_{};
    std::array<PhantomCore::Visual2DNode *, 4> menuButtons_{};
    std::array<PhantomCore::NodeId, 4> menuButtonIds_{};
    PhantomCore::Visual2DNode *selectionCursor_{};
    std::size_t selectedMenuIndex_{};
    TitlePlayerView player_;
};

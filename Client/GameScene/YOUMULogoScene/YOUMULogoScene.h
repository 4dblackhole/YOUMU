#pragma once

#include "PhantomCore.h"
#include "Texts/TextCatalog.h"
#include "App/OptionSettings.h"
#include "App/SkinSetSelection.h"
#include "Submodules/LogoView.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// Presents the YOUMU title screen. The authored image panels remain
// centered at every viewport aspect ratio, while one Canvas tree owns the
// mouse/keyboard menu, its movable selection cursor and the music player.
// The player plays the song library the game song select shares.
class SongLibrary;
struct SongCatalogEntry;
struct SongCatalogPattern;
class UiTheme;
struct TitlePlayerRequest;
class YOUMULogoScene final : public PhantomCore::GameScene
{
  public:
    // skin, theme, library: the game client's, which outlive every Scene.
    YOUMULogoScene(PhantomCore::ScreenVisual2DManager &screenVisuals,
                        TextCatalog &texts,
                        OptionSettings &options,
                        SkinSetSelection &skin,
                        const UiTheme &theme,
                        SongLibrary &library);

    ~YOUMULogoScene() override;
    void Initialize(const PhantomCore::EngineServices &services) override;
    void BeginScene() override;
    void EndScene() noexcept override;
    void Update(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes) override;
    void Render(const PhantomCore::RenderContext &context) override;
    void OnResize(std::uint32_t width, std::uint32_t height) override;
    void Shutdown() noexcept override;

  private:
    // The catalog text the player's title and artist were decoded from.
    struct PlayerTextSource
    {
        std::filesystem::path metadataPath;
        std::string romanizedName;
        std::string romanizedArtist;
        std::vector<std::string> names;
        std::vector<std::string> artists;
        TextNotation notation{};

        [[nodiscard]] bool Matches(const SongCatalogEntry &song, TextNotation shown) const noexcept;
    };
    // The chart the player's artwork path was built from.
    struct ArtworkSource
    {
        std::filesystem::path patternPath;
        std::filesystem::path backgroundFile;

        [[nodiscard]] bool Matches(const SongCatalogPattern &chart) const noexcept;
    };

    void Run(TitlePlayerCommand::TogglePlay);
    void Run(TitlePlayerCommand::Stop);
    void Run(TitlePlayerCommand::Next);
    void Run(TitlePlayerCommand::Previous);
    void Run(TitlePlayerCommand::Seek seek);
    void ShowPlayer();
    void ShowArtwork(const SongCatalogEntry &song);
    void Run(LogoMenuCommand::StartGame, PhantomCore::SceneManager &scenes);
    void Run(LogoMenuCommand::OpenEditor, PhantomCore::SceneManager &scenes);
    void Run(LogoMenuCommand::Quit, PhantomCore::SceneManager &scenes);

    // The game client's; game song select borrows the same one, so a song keeps playing and stays selected between
    // them. The engine's Shutdown destroys the Scenes before the game client's members.
    PhantomCore::Borrowed<SongLibrary> library_;
    // The title player shows the song in the chosen notation. Borrowed from YOUMUGame, which outlives its
    // Scenes: the engine's Shutdown destroys them before it.
    PhantomCore::Borrowed<OptionSettings> options_;
    LogoView view_;
    // What the player shows, updated in place each frame. The title and artist are decoded again only when
    // playerText_ no longer matches the focused song, so a playing song costs no text work per frame.
    TitlePlayerDisplay player_;
    std::optional<PlayerTextSource> playerText_; // Empty while there is no song.
    // The artwork path is built again only when the chart it comes from or that chart's BG file changes. Empty
    // while there is no song, after the title and artist were decoded again, and for a song without charts.
    std::optional<ArtworkSource> artworkSource_;
    // Game Start hands the song to song select; every other exit silences it.
    bool keepPlaybackOnExit_{};
};

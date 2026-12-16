#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "Presentation/UiCanvas.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>

// The song the title player shows; it changes only when the library focuses another song or chart.
struct TitlePlayerSong
{
    std::wstring title;
    std::wstring artist;
    std::optional<std::filesystem::path> artwork; // The chart BG shown as album art; none without one.
};

// Where the current song is; it changes every frame while it plays.
struct TitlePlayerPlayback
{
    bool playing{};
    std::uint64_t positionMicroseconds{};
    std::optional<std::uint64_t> durationMicroseconds;
};

// What the title player shows for the shared song library's current song. Without a song the playback
// stays at its defaults.
struct TitlePlayerDisplay
{
    std::optional<TitlePlayerSong> song;
    TitlePlayerPlayback playback;
};

// What the player asks the title Scene to do on the song library.
struct TitlePlayerCommand final
{
    struct TogglePlay {};
    struct Stop {};
    struct Next {};
    struct Previous {};
    struct Seek { float ratio{}; }; // 0..1 of the song length.
    using Any = std::variant<TogglePlay, Stop, Next, Previous, Seek>;
};

// The music player above the title menu: album art, artist and title, a seek bar that can be
// clicked or dragged, and play/pause, stop and next buttons. It only presents and reports intents.
class TitlePlayerView final
{
  public:
    // skin: the game client's selection, which outlives every Scene and the views they own.
    TitlePlayerView(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                    const UiFonts &fonts) noexcept
        : visuals_(visuals), skin_(skin), fonts_(fonts)
    {
    }

    void Create(PhantomCore::Visual2DNode &board);
    // Places the player above the menu, centred like it on boards wider than 16:9. pixelScale: screen pixels per
    // board unit; the album art is read just large enough for its box at that scale, and read again only when a
    // larger scale needs a larger size step.
    void Layout(PhantomCore::Size board, float pixelScale);
    void SetDisplay(const TitlePlayerDisplay &display);
    // Clicks on the player's buttons.
    [[nodiscard]] std::optional<TitlePlayerCommand::Any> ProcessAction(const PhantomCore::Action &action) const;
    // Press on the seek bar starts a drag; the release seeks to where it ends.
    [[nodiscard]] std::optional<TitlePlayerCommand::Any> ProcessSeekPointer(const PhantomCore::InputState &input,
                                                                       std::optional<PhantomCore::Point> canvasPointer,
                                                                       PhantomCore::NodeId hovered);
    void CancelSeek() noexcept;
    [[nodiscard]] bool HasSong() const noexcept { return display_.song.has_value(); }
    // The transport buttons, for their tooltips.
    [[nodiscard]] const PhantomCore::Visual2DNode *PlayButton() const noexcept
    {
        return nodes_ ? nodes_->playButton.Get() : nullptr;
    }
    [[nodiscard]] const PhantomCore::Visual2DNode *StopButton() const noexcept
    {
        return nodes_ ? nodes_->stopButton.Get() : nullptr;
    }
    [[nodiscard]] const PhantomCore::Visual2DNode *NextButton() const noexcept
    {
        return nodes_ ? nodes_->nextButton.Get() : nullptr;
    }
    [[nodiscard]] bool SeekDragging() const noexcept { return seekDrag_.has_value(); }
    void Reset() noexcept;

  private:
    // Nodes of the board's Canvas, which owns them; LogoView calls Reset before releasing that Canvas.
    struct Nodes
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> artworkBox, artworkImage, artworkFrame;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> musicIcon, artistLabel, titleLabel, elapsedLabel, lengthLabel;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> seekTrack, seekFill, seekKnob;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> playButton, playIcon, stopButton;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> stopIcon, nextButton, nextIcon;
        PhantomCore::ImageHandle playImage{}, pauseImage{};
    };

    void CreateArtwork(PhantomCore::Visual2DNode &board, Nodes &nodes);
    void CreateInformation(PhantomCore::Visual2DNode &board, Nodes &nodes);
    void CreateControls(PhantomCore::Visual2DNode &board, Nodes &nodes);
    void ApplySong();
    void ApplyArtwork(const std::optional<std::filesystem::path> &path);
    // The album art leased for artworkFit_, or none when the file does not load.
    [[nodiscard]] std::optional<PhantomCore::ImageLease> LeaseArtwork(const std::filesystem::path &path);
    // The shown art was read for a smaller size step than its box now needs.
    [[nodiscard]] bool ArtworkTooSmall() const noexcept;
    [[nodiscard]] bool ArtworkReleased() const noexcept;
    void LayoutArtworkImage();
    void ApplyProgress();
    [[nodiscard]] float SeekRatioAt(PhantomCore::Point canvasPointer) const;

    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    // The game client's; it outlives the view (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiFonts> fonts_;         // The same.
    TitlePlayerDisplay display_;
    std::optional<float> seekDrag_;
    std::optional<PhantomCore::Size> artworkImageSize_; // None without artwork.
    std::optional<std::filesystem::path> artworkPath_;
    // The shown album art; the art sprite borrows its handle.
    PhantomCore::ImageLease artwork_;
    // The line icons' images, leased again by Create. Reset keeps them: LogoView releases the Canvas after it and
    // declares this view before its Canvas handle.
    struct Icons
    {
        PhantomCore::ImageLease music, play, pause, next;
    };
    Icons icons_;
    // The screen pixels the art box covers now, and those the shown art was read for.
    PhantomCore::ImageFit artworkFit_{};
    PhantomCore::ImageFit artworkReadFit_{};
    std::wstring elapsedText_;
    std::wstring lengthText_;
    float boardHeight_{ui_canvas::ReferenceSize.height};
    float originX_{};
    // Set by Create once every node exists, so each pointer in it is non-null; empty before and after Reset.
    std::optional<Nodes> nodes_;
};

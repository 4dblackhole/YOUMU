#include "TitlePlayerView.h"
#include "Presentation/BackgroundLayout.h"
#include "App/AssetPaths.h"
#include "GameScene/MusicSelectScene/Submodules/MusicPlayerState.h"
#include "LogoStyle.h"
#include <algorithm>
#include <variant>
using namespace PhantomCore;

using namespace logo_ui;

namespace
{
    // UI-02 title player, logical pixels with a top-left origin on the 1280-wide reference board.
    constexpr Rect ArtworkBounds{320.0F, 112.0F, 160.0F, 160.0F};
    // The frame adds a 10px shadow right and below the picture.
    constexpr Rect ArtworkFrameBounds{320.0F, 112.0F, 170.0F, 170.0F};
    constexpr Rect MusicIconBounds{508.0F, 126.0F, 16.0F, 16.0F};
    constexpr Rect ArtistBounds{530.0F, 124.0F, 430.0F, 20.0F};
    constexpr Rect TitleBounds{508.0F, 146.0F, 452.0F, 38.0F};
    constexpr Rect ElapsedBounds{508.0F, 198.0F, 40.0F, 20.0F};
    constexpr Rect LengthBounds{920.0F, 198.0F, 40.0F, 20.0F};
    constexpr Rect SeekBounds{558.0F, 199.0F, 352.0F, 18.0F};
    // The elapsed fill is a 4px line through the bar; the knob is a 4x14 bar on its right end.
    constexpr float SeekFillTop = 7.0F, SeekFillHeight = 4.0F;
    constexpr float SeekKnobTop = 2.0F;
    constexpr Size SeekKnobSize{4.0F, 14.0F};
    // User decision: play/pause, stop and next only, laid out with the mockup's spacing.
    constexpr Rect PlayBounds{508.0F, 228.0F, 68.0F, 44.0F};
    constexpr Rect StopBounds{584.0F, 228.0F, 44.0F, 44.0F};
    constexpr Rect NextBounds{636.0F, 228.0F, 44.0F, 44.0F};
    constexpr float PlayIconSize = 24.0F, ButtonIconSize = 22.0F, StopGlyphSize = 12.0F;
    constexpr Color EmptyArtwork{.918F, .949F, 1.0F, 1.0F};
    constexpr Color Clear{1.0F, 1.0F, 1.0F, 0.0F};
    // Skinned parts draw their image at the fallback's opacity, so fallbacks stay opaque.
    constexpr Color SeekTrackFallback{.247F, .435F, .659F, 1.0F};
    constexpr float DisabledIconAlpha = 0.4F;

    [[nodiscard]] ImageLease IconImage(ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                                       const wchar_t *name)
    {
        return LeaseSkinImage(visuals, skin, Common(skin, name));
    }

    // A skinned part keeps its fallback colour only while the skin has no image for it.
    void BindPart(Visual2DNode &node, ScreenVisual2DManager &visuals, const SkinSetSelection &skin, const char *key,
                  const Color fallback)
    {
        VisualStyle style{};
        style.normal = style.hovered = style.pressed = fallback;
        style.disabled = {fallback.red, fallback.green, fallback.blue, fallback.alpha * 0.45F};
        SetSkinBaseStyle(node, style);
        RequireComponent<SpriteVisualComponent>(node).SetCornerRadius(0.0F);
        BindSkinImage(node, visuals, skin, "Logo", key);
    }

    void StyleLabel(Visual2DNode &node, const TextFont &font, const float size, const std::uint16_t weight,
                    const Color color, const TextAlignment alignment = TextAlignment::Leading)
    {
        auto &text = RequireComponent<TextVisualComponent>(node);
        text.SetFont(font);
        text.SetFontSize(size);
        text.SetFontWeight(weight);
        text.SetTextColor(color);
        text.SetHorizontalAlignment(alignment);
    }

    void SetCaption(const UiFonts &fonts, Visual2DNode &node, const std::wstring &value)
    {
        auto &text = RequireComponent<TextVisualComponent>(node);
        text.SetFont(fonts.Text(value));
        text.SetText(value);
    }

    [[nodiscard]] bool SameSong(const std::optional<TitlePlayerSong> &left, const std::optional<TitlePlayerSong> &right)
    {
        if (left.has_value() != right.has_value())
            return false;
        if (!left)
            return true;
        return left->title == right->title && left->artist == right->artist;
    }

    // No song has no album art.
    [[nodiscard]] bool SameArtwork(const std::optional<TitlePlayerSong> &left,
                                   const std::optional<TitlePlayerSong> &right)
    {
        const std::filesystem::path none;
        return (left ? left->artwork : none) == (right ? right->artwork : none);
    }

    void SetIconAlpha(Visual2DNode &icon, const Color color, const bool enabled)
    {
        RequireComponent<SpriteVisualComponent>(icon).SetTint(
            {color.red, color.green, color.blue, enabled ? color.alpha : color.alpha * DisabledIconAlpha});
    }
} // namespace

void TitlePlayerView::Create(Visual2DNode &board)
{
    icons_ = {IconImage(*visuals_, *skin_, L"Icons.music"), IconImage(*visuals_, *skin_, L"Icons.play"),
              IconImage(*visuals_, *skin_, L"Icons.pause"), IconImage(*visuals_, *skin_, L"Icons.next")};
    Nodes nodes;
    CreateArtwork(board, nodes);
    CreateInformation(board, nodes);
    CreateControls(board, nodes);
    nodes_ = nodes;
    ApplySong();
}

void TitlePlayerView::CreateArtwork(Visual2DNode &board, Nodes &nodes)
{
    nodes.artworkBox = CreatePanel(board, {}, "YOUMU.PlayerArtworkEmpty");
    auto &box = RequireComponent<SpriteVisualComponent>(*nodes.artworkBox);
    box.SetTint(EmptyArtwork);
    box.SetCornerRadius(0.0F);
    nodes.artworkImage = CreateSprite(board, {}, {}, "YOUMU.PlayerArtwork");
    RequireComponent<SpriteVisualComponent>(*nodes.artworkImage).SetTint(ui_colors::White);
    nodes.artworkImage->SetVisible(false);
    nodes.artworkFrame = CreateSprite(board, {}, {}, "YOUMU.PlayerArtworkFrame");
    BindPart(*nodes.artworkFrame, *visuals_, *skin_, "Player.ArtFrame", ui_colors::White);
    for (auto *node : {nodes.artworkBox.Get(), nodes.artworkImage.Get(), nodes.artworkFrame.Get()})
        node->SetZIndex(10);
}

void TitlePlayerView::CreateInformation(Visual2DNode &board, Nodes &nodes)
{
    nodes.musicIcon = CreateSprite(board, {}, icons_.music.Get(), "YOUMU.PlayerMusicIcon");
    nodes.artistLabel = CreateLabel(board, {}, L"", "YOUMU.PlayerArtist");
    StyleLabel(*nodes.artistLabel, fonts_->Text(), 15.0F, 700, ui_colors::theme::Caption);
    nodes.titleLabel = CreateLabel(board, {}, L"", "YOUMU.PlayerTitle");
    StyleLabel(*nodes.titleLabel, fonts_->Text(), 30.0F, 900, ui_colors::theme::Ink);
    const auto number = fonts_->Number(700, false);
    nodes.elapsedLabel = CreateLabel(board, {}, L"", "YOUMU.PlayerElapsed");
    StyleLabel(*nodes.elapsedLabel, number.font, 15.0F, number.weight, ui_colors::theme::InkSoft);
    nodes.lengthLabel = CreateLabel(board, {}, L"", "YOUMU.PlayerLength");
    StyleLabel(*nodes.lengthLabel, number.font, 15.0F, number.weight, ui_colors::theme::InkSoft,
               TextAlignment::Trailing);

    // The bar is the click and drag target; fill and knob only show the position.
    nodes.seekTrack = CreateSprite(board, {}, {}, "YOUMU.PlayerSeek");
    BindPart(*nodes.seekTrack, *visuals_, *skin_, "Player.SeekTrack", SeekTrackFallback);
    nodes.seekTrack->AddComponent<RectangleCollider2DComponent>();
    nodes.seekTrack->AddComponent<PointerReceiverComponent>();
    nodes.seekFill = CreateSprite(board, {}, {}, "YOUMU.PlayerSeekFill");
    BindPart(*nodes.seekFill, *visuals_, *skin_, "Player.SeekFill", ui_colors::theme::Brand);
    nodes.seekKnob = CreateSprite(board, {}, {}, "YOUMU.PlayerSeekKnob");
    BindPart(*nodes.seekKnob, *visuals_, *skin_, "Player.SeekKnob", ui_colors::theme::Ink);
    for (auto *node :
         {nodes.musicIcon.Get(), nodes.artistLabel.Get(), nodes.titleLabel.Get(), nodes.elapsedLabel.Get(),
          nodes.lengthLabel.Get(), nodes.seekTrack.Get()})
        node->SetZIndex(10);
    nodes.seekFill->SetZIndex(11);
    nodes.seekKnob->SetZIndex(12);
}

void TitlePlayerView::CreateControls(Visual2DNode &board, Nodes &nodes)
{
    nodes.playImage = icons_.play.Get();
    nodes.pauseImage = icons_.pause.Get();

    nodes.playButton = CreateButton(board, {}, L"", "YOUMU.PlayerPlay");
    BindPart(*nodes.playButton, *visuals_, *skin_, "Player.PlayButton", ui_colors::theme::Brand);
    nodes.playIcon = CreateSprite(*nodes.playButton, {(PlayBounds.width - PlayIconSize) * 0.5F,
                                                      (PlayBounds.height - PlayIconSize) * 0.5F,
                                             PlayIconSize, PlayIconSize},
                              nodes.playImage, "Icon");

    // Stop and next are bare icons that light up on hover, as in the mockup.
    const auto iconButton = [this, &board](const char *name) -> Visual2DNode & {
        auto &button = CreateButton(board, {}, L"", name);
        VisualStyle style{};
        style.normal = style.disabled = Clear;
        style.hovered = {1.0F, 1.0F, 1.0F, 0.6F};
        style.pressed = {1.0F, 1.0F, 1.0F, 0.85F};
        SetSkinBaseStyle(button, style);
        RequireComponent<SpriteVisualComponent>(button).SetCornerRadius(2.0F);
        return button;
    };
    nodes.stopButton = iconButton("YOUMU.PlayerStop");
    // The skin has no stop icon; a filled square reads as stop next to the line icons.
    nodes.stopIcon = CreatePanel(*nodes.stopButton, {(StopBounds.width - StopGlyphSize) * 0.5F,
                                                     (StopBounds.height - StopGlyphSize) * 0.5F,
                                            StopGlyphSize, StopGlyphSize},
                             "Icon");
    RequireComponent<SpriteVisualComponent>(*nodes.stopIcon).SetCornerRadius(1.0F);
    nodes.nextButton = iconButton("YOUMU.PlayerNext");
    nodes.nextIcon = CreateSprite(*nodes.nextButton, {(NextBounds.width - ButtonIconSize) * 0.5F,
                                                      (NextBounds.height - ButtonIconSize) * 0.5F,
                                             ButtonIconSize, ButtonIconSize},
                              icons_.next.Get(), "Icon");
    for (auto *node : {nodes.playButton.Get(), nodes.stopButton.Get(), nodes.nextButton.Get()})
        node->SetZIndex(10);
}

void TitlePlayerView::Layout(const Size board, const float pixelScale)
{
    if (!nodes_)
        return;
    artworkFit_ = ImageFitFor({ArtworkBounds.width, ArtworkBounds.height}, pixelScale);
    if (ArtworkTooSmall())
        ApplyArtwork(artworkPath_);
    boardHeight_ = board.height;
    originX_ = (board.width - ReferenceSize.width) * 0.5F;
    const auto place = [this](Visual2DNode &node, const Rect bounds) {
        node.SetBounds(TopLeft({bounds.x + originX_, bounds.y, bounds.width, bounds.height}, boardHeight_));
    };
    place(*nodes_->artworkBox, ArtworkBounds);
    place(*nodes_->artworkImage, ArtworkBounds);
    place(*nodes_->artworkFrame, ArtworkFrameBounds);
    place(*nodes_->musicIcon, MusicIconBounds);
    place(*nodes_->artistLabel, ArtistBounds);
    place(*nodes_->titleLabel, TitleBounds);
    place(*nodes_->elapsedLabel, ElapsedBounds);
    place(*nodes_->lengthLabel, LengthBounds);
    place(*nodes_->seekTrack, SeekBounds);
    place(*nodes_->playButton, PlayBounds);
    place(*nodes_->stopButton, StopBounds);
    place(*nodes_->nextButton, NextBounds);
    LayoutArtworkImage();
    ApplyProgress();
}

void TitlePlayerView::SetDisplay(const TitlePlayerDisplay &display)
{
    const bool songChanged = !SameSong(display.song, display_.song);
    const bool artworkChanged = !SameArtwork(display.song, display_.song);
    const bool playingChanged = display.playback.playing != display_.playback.playing;
    display_ = display;
    if (!display_.song)
        seekDrag_.reset();
    if (songChanged)
        ApplySong();
    // Another screen that registered the same file at the same size step may release it; a released album art
    // registers again.
    if (artworkChanged || songChanged || ArtworkReleased())
        ApplyArtwork(display_.song ? display_.song->artwork : std::filesystem::path{});
    if ((playingChanged || songChanged) && nodes_)
        RequireComponent<SpriteVisualComponent>(*nodes_->playIcon).SetImage(display_.playback.playing ? nodes_->pauseImage : nodes_->playImage);
    ApplyProgress();
}

void TitlePlayerView::ApplySong()
{
    if (!nodes_)
        return;
    // Without a song the art is an empty box, the text is blank and the controls are off.
    const bool enabled = display_.song.has_value();
    SetCaption(*fonts_, *nodes_->titleLabel, enabled ? display_.song->title : std::wstring{});
    SetCaption(*fonts_, *nodes_->artistLabel, enabled ? display_.song->artist : std::wstring{});
    nodes_->musicIcon->SetVisible(enabled);
    RequireComponent<SpriteVisualComponent>(*nodes_->musicIcon).SetTint(ui_colors::sky::Accent);
    for (auto *node : {nodes_->playButton.Get(), nodes_->stopButton.Get(), nodes_->nextButton.Get(),
                       nodes_->seekTrack.Get()})
        node->SetEnabled(enabled);
    SetIconAlpha(*nodes_->playIcon, ui_colors::White, enabled);
    SetIconAlpha(*nodes_->stopIcon, ui_colors::theme::InkSoft, enabled);
    SetIconAlpha(*nodes_->nextIcon, ui_colors::theme::InkSoft, enabled);
    RequireComponent<SpriteVisualComponent>(*nodes_->playIcon).SetImage(display_.playback.playing ? nodes_->pauseImage : nodes_->playImage);
}

bool TitlePlayerView::ArtworkReleased() const noexcept
{
    return artwork_ && !DrawableImageSize(*visuals_, artwork_.Get());
}

void TitlePlayerView::ApplyArtwork(const std::filesystem::path &path)
{
    if (!nodes_)
        return;
    const bool released = ArtworkReleased();
    if (path == artworkPath_ && !released && !ArtworkTooSmall())
        return;
    // The same art read for a larger box: a read that fails keeps the smaller one shown.
    const bool growing = path == artworkPath_ && artwork_ && !released;
    artworkPath_ = path;
    std::optional<ImageLease> image = LeaseArtwork(path);
    if (!image && growing)
    {
        artworkReadFit_ = artworkFit_;
        return;
    }
    // The player keeps one album art, so stepping through many songs here does not pile up images. The new art is
    // leased first, so a larger step of the same file may borrow the old one's texture; the old lease ends after.
    auto &sprite = RequireComponent<SpriteVisualComponent>(*nodes_->artworkImage);
    artwork_ = image ? std::move(*image) : ImageLease{};
    artworkImageSize_ = artwork_ ? DrawableImageSize(*visuals_, artwork_.Get()).value_or(Size{}) : Size{};
    artworkReadFit_ = artworkFit_;
    sprite.SetImage(artwork_.Get());
    nodes_->artworkImage->SetVisible(static_cast<bool>(artwork_));
    if (artwork_)
        LayoutArtworkImage();
}

std::optional<ImageLease> TitlePlayerView::LeaseArtwork(const std::filesystem::path &path)
{
    if (path.empty())
        return std::nullopt;
    try
    {
        auto leased = visuals_->TryLeaseImage(path, artworkFit_);
        auto *const found = std::get_if<ImageLease>(&leased);
        // Artwork that does not load keeps the empty box, like the failures caught below.
        if (found == nullptr || !DrawableImageSize(*visuals_, found->Get()))
            return std::nullopt;
        return std::move(*found);
    }
    catch (const std::exception &)
    {
        // Missing or corrupt artwork keeps the empty box until the song changes.
        return std::nullopt;
    }
}

bool TitlePlayerView::ArtworkTooSmall() const noexcept
{
    return artwork_ && ImageFitGrew(artworkReadFit_, artworkFit_);
}

void TitlePlayerView::LayoutArtworkImage()
{
    if (!nodes_ || artworkImageSize_.width <= 0 || artworkImageSize_.height <= 0)
        return;
    // Cover the square from the middle of the chart background, like the song select jacket.
    const auto scale = std::max(ArtworkBounds.width / artworkImageSize_.width,
                                ArtworkBounds.height / artworkImageSize_.height);
    const Float2 uvScale{ArtworkBounds.width / (artworkImageSize_.width * scale),
                         ArtworkBounds.height / (artworkImageSize_.height * scale)};
    RequireComponent<SpriteVisualComponent>(*nodes_->artworkImage).SetUvTransform(
        uvScale, {(1 - uvScale.x) * .5F, (1 - uvScale.y) * .5F});
}

void TitlePlayerView::ApplyProgress()
{
    if (!nodes_)
        return;
    const bool hasSong = display_.song.has_value();
    const auto duration = hasSong ? display_.playback.durationMicroseconds.value_or(0) : 0;
    const auto shown = seekDrag_ && duration > 0
                           ? static_cast<std::uint64_t>(static_cast<double>(*seekDrag_) * static_cast<double>(duration))
                           : display_.playback.positionMicroseconds;
    const float ratio = duration > 0 ? std::clamp(static_cast<float>(static_cast<double>(shown) / static_cast<double>(duration)), 0.0F, 1.0F)
                                     : 0.0F;
    const float fillWidth = SeekBounds.width * ratio;
    const float left = SeekBounds.x + originX_;
    nodes_->seekFill->SetVisible(fillWidth > 0.0F);
    if (fillWidth > 0.0F)
    {
        // The fill shows the part of its image that has played, cropped from the left.
        nodes_->seekFill->SetBounds(TopLeft({left, SeekBounds.y + SeekFillTop, fillWidth, SeekFillHeight},
                                            boardHeight_));
        RequireComponent<SpriteVisualComponent>(*nodes_->seekFill).SetUvTransform({ratio, 1.0F}, {0.0F, 0.0F});
    }
    nodes_->seekKnob->SetVisible(hasSong && duration > 0);
    nodes_->seekKnob->SetBounds(TopLeft({left + fillWidth - SeekKnobSize.width * 0.5F, SeekBounds.y + SeekKnobTop,
                                  SeekKnobSize.width, SeekKnobSize.height},
                                 boardHeight_));

    auto elapsed = hasSong ? FormatPlayerTime(shown) : std::wstring{};
    auto length = hasSong && duration > 0 ? FormatPlayerTime(duration) : std::wstring{};
    if (hasSong && duration == 0)
        length = L"-:--";
    if (elapsed != elapsedText_)
    {
        elapsedText_ = std::move(elapsed);
        RequireComponent<TextVisualComponent>(*nodes_->elapsedLabel).SetText(elapsedText_);
    }
    if (length != lengthText_)
    {
        lengthText_ = std::move(length);
        RequireComponent<TextVisualComponent>(*nodes_->lengthLabel).SetText(lengthText_);
    }
}

std::optional<TitlePlayerCommand::Any> TitlePlayerView::ProcessAction(const Action &action) const
{
    if (action.Type() != ActionType::Clicked || !display_.song || !nodes_)
        return std::nullopt;
    if (action.source == nodes_->playButton->Id())
        return TitlePlayerCommand::TogglePlay{};
    if (action.source == nodes_->stopButton->Id())
        return TitlePlayerCommand::Stop{};
    if (action.source == nodes_->nextButton->Id())
        return TitlePlayerCommand::Next{};
    return std::nullopt;
}

std::optional<TitlePlayerCommand::Any> TitlePlayerView::ProcessSeekPointer(const InputState &input,
                                                                      const std::optional<Point> canvasPointer,
                                                                      const NodeId hovered)
{
    const bool seekable = display_.song && display_.playback.durationMicroseconds.value_or(0) > 0;
    if (!seekable || !nodes_)
    {
        CancelSeek();
        return std::nullopt;
    }
    const bool pressedOnBar = input.WasMouseButtonPressed(MouseButton::Left) && hovered == nodes_->seekTrack->Id();
    if (pressedOnBar && canvasPointer)
        seekDrag_ = SeekRatioAt(*canvasPointer);
    if (!seekDrag_)
        return std::nullopt;
    if (canvasPointer)
        seekDrag_ = SeekRatioAt(*canvasPointer);
    std::optional<TitlePlayerCommand::Any> request;
    if (input.WasMouseButtonReleased(MouseButton::Left))
        request = TitlePlayerCommand::Seek{*seekDrag_};
    const bool held = input.IsMouseButtonDown(MouseButton::Left);
    if (request || !held)
        seekDrag_.reset();
    ApplyProgress();
    return request;
}

void TitlePlayerView::CancelSeek() noexcept
{
    seekDrag_.reset();
}

float TitlePlayerView::SeekRatioAt(const Point canvasPointer) const
{
    const Rect bar = nodes_->seekTrack->BoundsInCanvas();
    if (bar.width <= 0.0F)
        return 0.0F;
    return std::clamp((canvasPointer.x - bar.x) / bar.width, 0.0F, 1.0F);
}

void TitlePlayerView::Reset() noexcept
{
    seekDrag_.reset();
    artworkPath_.clear();
    artworkImageSize_ = {};
    elapsedText_.clear();
    lengthText_.clear();
    display_ = {};
    // The art sprite lets go of the image before its lease ends.
    if (auto *const sprite = nodes_ ? nodes_->artworkImage->GetComponent<SpriteVisualComponent>() : nullptr)
        sprite->SetImage({});
    artwork_.Reset();
    nodes_.reset();
}

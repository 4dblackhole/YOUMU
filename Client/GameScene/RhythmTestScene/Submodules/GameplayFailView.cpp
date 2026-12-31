#include "GameplayFailView.h"

#include "App/AssetPaths.h"
#include "Presentation/Gameplay/GameplaySupport.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiColors.h"

#include <algorithm>
#include <cmath>

using namespace PhantomCore;

namespace
{
    // Larger than any supported aspect, centred on the Canvas, so every edge stays covered.
    constexpr float CoverExtent = 20000.0F;
    // The moments of the failure, in seconds since the play failed.
    constexpr float SlashStart = 0.10F, SlashEnd = 0.20F, SplitStart = 0.36F, WordStart = 0.68F, FadeStart = 1.55F,
                    End = 1.80F;
    // The design's width; lengths along the line grow with a wider screen.
    constexpr float DesignWidth = 1280.0F;
    // How far each half goes: a little while the cut stands still, the rest once the screen splits. For each unit off
    // the line it slides SplitSlide units along it.
    constexpr float CreepDistance = 3.0F, SplitDistance = 317.0F, SplitSlide = 0.35F;
    constexpr float Pi = 3.14159265358979323846F;

    // The colours behind the halves, of the dimming and the last fade, of the flash and of the bits.
    constexpr Color Behind{0x07 / 255.0F, 0x0C / 255.0F, 0x1A / 255.0F, 1.0F};
    constexpr Color Dark{0x04 / 255.0F, 0x08 / 255.0F, 0x1A / 255.0F, 1.0F};
    constexpr Color Flash{225 / 255.0F, 240 / 255.0F, 255 / 255.0F, 1.0F};
    constexpr Color PaleBit{0xDF / 255.0F, 0xF0 / 255.0F, 0xFF / 255.0F, 1.0F};
    constexpr Color RoseBit{0xFF / 255.0F, 0xD9 / 255.0F, 0xE4 / 255.0F, 1.0F};

    // The pictures' sizes in design units (they are drawn at twice that). The streak's blade is BladeLength of its
    // picture's width; the line's core is 3 of its 48.
    constexpr Size SlashPicture{608.0F, 130.0F}, WordPicture{900.0F, 340.0F};
    constexpr float BladeLength = 512.0F, LinePictureHeight = 48.0F;

    [[nodiscard]] float Part(const float seconds, const float from, const float to) noexcept
    {
        return std::clamp((seconds - from) / (to - from), 0.0F, 1.0F);
    }
    [[nodiscard]] float EaseOut(const float x) noexcept
    {
        return 1.0F - (1.0F - x) * (1.0F - x) * (1.0F - x);
    }
    [[nodiscard]] float EaseIn(const float x) noexcept
    {
        return x * x;
    }
    [[nodiscard]] float EaseInOut(const float x) noexcept
    {
        const float back = -2.0F * x + 2.0F;
        return x < 0.5F ? 4.0F * x * x * x : 1.0F - back * back * back * 0.5F;
    }
    // The same number for the same bit every time: 0..1.
    [[nodiscard]] float Scatter(const std::size_t index) noexcept
    {
        const double wave = std::sin(static_cast<double>(index) * 127.1 + 3.7) * 43758.5453;
        return static_cast<float>(wave - std::floor(wave));
    }
    [[nodiscard]] Color WithAlpha(const Color color, const float alpha) noexcept
    {
        return {color.red, color.green, color.blue, color.alpha * std::clamp(alpha, 0.0F, 1.0F)};
    }
    void Tint(Visual2DNode &node, const Color color)
    {
        RequireComponent<SpriteVisualComponent>(node).SetTint(color);
    }

    // The line's direction, to the right and up, the side of it the upper half is on, and the way that half goes: up and
    // to the left. The lower half goes the opposite way. Each is of length 1.
    struct CutLine
    {
        Point along, up, split;
        float angle{};
    };
    [[nodiscard]] CutLine Line() noexcept
    {
        const float angle = std::atan(ScreenCutRise), length = std::hypot(1.0F, SplitSlide);
        const Point along{std::cos(angle), std::sin(angle)}, up{-along.y, along.x};
        return {along, up, {(up.x - along.x * SplitSlide) / length, (up.y - along.y * SplitSlide) / length}, angle};
    }
    // How far each half has gone, how dark they are and how the screen shakes.
    struct Halves
    {
        float distance{}, brightness{}, shake{};
    };
    [[nodiscard]] Halves HalvesAt(const float seconds) noexcept
    {
        const float sinceSplit = seconds - SplitStart;
        Halves halves;
        halves.distance = CreepDistance * Part(seconds, SlashEnd, SplitStart) + SplitDistance * EaseInOut(Part(seconds, SplitStart, 1.15F));
        halves.brightness = 1.0F - 0.18F * Part(seconds, 0.0F, 0.06F) - 0.5F * EaseInOut(Part(seconds, SplitStart, 0.95F));
        halves.shake = sinceSplit > 0.0F ? 5.0F * std::exp(-sinceSplit * 16.0F) * std::sin(sinceSplit * 110.0F) : 0.0F;
        return halves;
    }
    void Turn(Visual2DNode &pivot, const Point at, const float angle)
    {
        pivot.SetBounds({at.x, at.y, 0.0F, 0.0F});
        pivot.Transform().SetRotationRollPitchYaw(0.0F, 0.0F, angle);
    }
    // Lays the picture out around its pivot's corner.
    void Centre(Visual2DNode &picture, const Size size)
    {
        picture.SetBounds({-size.width * 0.5F, -size.height * 0.5F, size.width, size.height});
    }
} // namespace

GameplayFailView::Turned GameplayFailView::CreateTurned(Visual2DNode &parent, const ImageHandle image, const char *const name)
{
    auto &pivot = parent.CreateChild(name);
    auto &picture = image ? CreateSprite(pivot, {}, image, name) : CreatePanel(pivot, {}, name);
    return {pivot, picture};
}

void GameplayFailView::Create()
{
    const auto image = [this](const wchar_t *const key) { return LeaseSkinImage(*visuals_, *skin_, InGame(*skin_, key)); };
    images_ = {image(ImageNames[0]), image(ImageNames[1]), image(ImageNames[2]), image(ImageNames[3])};
    auto &root = CreatePlayCanvas(*visuals_, handle_, CanvasOrder).CreateNode(Anchor::Center, "Gameplay.Fail");
    root_ = root;
    const Rect everything{-CoverExtent * 0.5F, -CoverExtent * 0.5F, CoverExtent, CoverExtent};
    // In the order they lie over one another.
    cover_ = CreatePanel(root, everything, "Gameplay.Fail.Behind");
    Tint(*cover_, Behind);
    lower_.screen = CreateSprite(root, {}, {}, "Gameplay.Fail.Lower");
    upper_.screen = CreateSprite(root, {}, {}, "Gameplay.Fail.Upper");
    dim_ = CreatePanel(root, everything, "Gameplay.Fail.Dim");
    lower_.line = CreateTurned(root, images_.line.Get(), "Gameplay.Fail.LowerLine");
    upper_.line = CreateTurned(root, images_.line.Get(), "Gameplay.Fail.UpperLine");
    slash_ = CreateTurned(root, images_.slash.Get(), "Gameplay.Fail.Slash");
    flash_ = CreatePanel(root, everything, "Gameplay.Fail.Flash");
    bits_.reserve(BitCount);
    for (std::size_t bit = 0; bit < BitCount; ++bit)
        bits_.push_back(CreateTurned(root, {}, "Gameplay.Fail.Bit"));
    lower_.word = CreateTurned(root, images_.wordLower.Get(), "Gameplay.Fail.WordLower");
    upper_.word = CreateTurned(root, images_.wordUpper.Get(), "Gameplay.Fail.WordUpper");
    fade_ = CreatePanel(root, everything, "Gameplay.Fail.Fade");
}

void GameplayFailView::Present(const double seconds)
{
    if (!handle_)
        Create();
    if (!shown_)
    {
        shown_ = true;
        static_cast<void>(handle_.SetVisible(true));
        root_->SetVisible(true);
    }
    cut_.Update();
    const float time = std::isfinite(seconds) ? static_cast<float>(std::clamp(seconds, 0.0, static_cast<double>(End))) : 0.0F;
    const Size screen = handle_.Get()->LogicalSize();
    const Halves halves = HalvesAt(time);
    // Until the screen's pictures are there the screen itself shows, dimmed; then its halves take its place.
    const bool cut = cut_.Ready();
    cover_->SetVisible(cut);
    Tint(*dim_, WithAlpha(Dark, cut ? 0.0F : 1.0F - halves.brightness));
    PresentSide(upper_, true, time, screen);
    PresentSide(lower_, false, time, screen);
    PresentSlash(time, screen.width);
    Tint(*flash_, WithAlpha(Flash, 0.16F * Part(time, SlashEnd - 0.03F, SlashEnd) * (1.0F - Part(time, SlashEnd, SlashEnd + 0.12F))));
    PresentBits(time, screen.width);
    Tint(*fade_, WithAlpha(Dark, Part(time, FadeStart, End)));
}

void GameplayFailView::PresentSide(Side &side, const bool upper, const float seconds, const Size screen)
{
    const CutLine line = Line();
    const Halves halves = HalvesAt(seconds);
    // The shake moves both halves the same way, and along the way they go: each half stays on one straight line.
    const float distance = (upper ? halves.distance : -halves.distance) - halves.shake;
    const Point moved{line.split.x * distance, line.split.y * distance};

    const bool cut = cut_.Ready();
    side.screen->SetVisible(cut);
    if (cut)
    {
        RequireComponent<SpriteVisualComponent>(*side.screen).SetImage(upper ? cut_.Upper() : cut_.Lower());
        side.screen->SetBounds({moved.x - screen.width * 0.5F, moved.y - screen.height * 0.5F, screen.width, screen.height});
        Tint(*side.screen, {halves.brightness, halves.brightness, halves.brightness, 1.0F});
    }

    // The line the blade left, along the half's edge: thin while the cut stands still, then it fades.
    const bool lineShown = seconds > SlashEnd;
    side.line.pivot->SetVisible(lineShown);
    if (lineShown)
    {
        Turn(*side.line.pivot, moved, line.angle);
        const float height = seconds < SplitStart ? LinePictureHeight * 0.5F : LinePictureHeight;
        Centre(*side.line.picture, {screen.width + 600.0F, height});
        Tint(*side.line.picture, WithAlpha(ui_colors::White, 0.9F * (1.0F - Part(seconds, 0.40F, 1.30F))));
    }

    // The word's half comes in larger and apart along the line, and settles.
    const bool wordShown = seconds > WordStart;
    side.word.pivot->SetVisible(wordShown);
    if (!wordShown)
        return;
    const float arrived = Part(seconds, WordStart, WordStart + 0.20F);
    const float scale = 1.0F + 0.35F * (1.0F - EaseOut(arrived));
    const float apart = (46.0F * (1.0F - EaseOut(Part(seconds, WordStart, WordStart + 0.28F))) + 1.5F) * scale;
    const float along = upper ? -apart : apart;
    Turn(*side.word.pivot, {line.along.x * along, line.along.y * along}, 0.0F);
    side.word.pivot->Transform().SetScale(scale, scale, 1.0F);
    Centre(*side.word.picture, WordPicture);
    Tint(*side.word.picture, WithAlpha(ui_colors::White, arrived));
}

void GameplayFailView::PresentSlash(const float seconds, const float screenWidth)
{
    const bool shown = seconds >= SlashStart && seconds < SplitStart;
    slash_.pivot->SetVisible(shown);
    if (!shown)
        return;
    const CutLine line = Line();
    // The streak runs from a little left of the screen to past its right edge: its head first, its tail after it.
    const float reach = 1500.0F * screenWidth / DesignWidth, lead = 75.0F;
    const float head = EaseOut(Part(seconds, SlashStart, SlashEnd - 0.02F));
    const float tail = EaseIn(Part(seconds, SlashStart + 0.05F, SplitStart - 0.03F));
    const float thickness = 1.0F - 0.9F * Part(seconds, SlashEnd, SplitStart - 0.03F);
    const float leftEnd = -screenWidth * 0.5F / line.along.x - lead;
    const float middle = leftEnd + reach * (head + tail) * 0.5F, length = std::max(reach * (head - tail), 0.0F);
    Turn(*slash_.pivot, {line.along.x * middle, line.along.y * middle}, line.angle);
    Centre(*slash_.picture, {length * SlashPicture.width / BladeLength, SlashPicture.height * thickness});
}

void GameplayFailView::PresentBits(const float seconds, const float screenWidth)
{
    const CutLine line = Line();
    const float since = seconds - SplitStart;
    // The line's ends at the screen's edges.
    const Point left{-screenWidth * 0.5F, -screenWidth * 0.5F * ScreenCutRise};
    for (std::size_t index = 0; index < bits_.size(); ++index)
    {
        const float life = 0.35F + 0.5F * Scatter(index + 50);
        const bool flying = since > 0.0F && since <= life;
        bits_[index].pivot->SetVisible(flying);
        if (!flying)
            continue;
        const float along = Scatter(index), side = Scatter(index + 99) < 0.5F ? -1.0F : 1.0F;
        const float speed = 120.0F + 420.0F * Scatter(index + 150), remaining = 1.0F - since / life;
        const float size = (1.4F + 2.6F * Scatter(index + 200)) * remaining;
        const Point at{left.x + screenWidth * along + (line.up.x * speed + line.along.x * 160.0F) * side * since,
                       left.y + screenWidth * ScreenCutRise * along + (line.up.y * speed + line.along.y * 160.0F) * side * since -
                           420.0F * since * since};
        Turn(*bits_[index].pivot, at, line.angle - side * since * 3.0F);
        Centre(*bits_[index].picture, {size * 6.0F, size * 1.2F});
        Tint(*bits_[index].picture, WithAlpha(index % 3 != 0 ? PaleBit : RoseBit, remaining));
    }
}

void GameplayFailView::Capture(const Visual2DCanvas &screen)
{
    if (shown_ && !cut_.Begun())
        cut_.Begin(screen);
}

void GameplayFailView::Hide() noexcept
{
    if (!shown_)
        return;
    shown_ = false;
    static_cast<void>(handle_.SetVisible(false));
    root_->SetVisible(false);
    // The halves' pictures go with the cut; the sprites that showed them show nothing until the next failure.
    for (Side *const side : {&upper_, &lower_})
        if (side->screen)
            RequireComponent<SpriteVisualComponent>(*side->screen).SetImage({});
    cut_.Reset();
}

void GameplayFailView::Shutdown() noexcept
{
    shown_ = false;
    cut_.Reset();
    root_.Reset();
    cover_.Reset();
    dim_.Reset();
    flash_.Reset();
    fade_.Reset();
    upper_ = {};
    lower_ = {};
    slash_ = {};
    bits_.clear();
    handle_.Reset();
    images_ = {};
}

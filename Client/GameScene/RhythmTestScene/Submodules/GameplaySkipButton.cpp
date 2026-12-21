#include "GameplaySkipButton.h"
#include "App/AssetPaths.h"
#include "Presentation/Gameplay/GameplaySupport.h"
#include "GameLog/GameLog.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiCanvas.h"


using namespace PhantomCore;

namespace
{
    // Right of the timing guide, under the lane (UI-02): the image's top 352 and its right edge 41.5 from the right
    // edge of the 1280x720 screen, so the slanted strip of the Default Skin stands 48 in.
    constexpr float RightMargin = 41.5F, Top = 352.0F;
} // namespace

void GameplaySkipButton::Create(const std::uint32_t width, const std::uint32_t height)
{
    handle_ = visuals_->CreateOwnedCanvas({ui_canvas::ReferenceSize, CanvasScaleMode::FixedHeight, {}, CanvasOrder});
    auto *canvas = handle_.Get();
    // Without a Canvas there is no button for this attempt and it is not asked for again; the skip key still works.
    if (canvas == nullptr)
    {
        createFailed_ = true;
        game_log::Write("SKIP button Canvas was not created; only the skip key skips.");
        return;
    }
    canvas->SetViewportSize({static_cast<float>(width), static_cast<float>(height)});
    images_ = {LeaseSkinImage(*visuals_, *skin_, InGame(*skin_, L"Skip")),
               LeaseSkinImage(*visuals_, *skin_, skin_->StateImage("InGame", "Skip", "Hovered"))};
    // Without a drawable image the button takes no room and cannot be pressed; the skip key still works.
    const auto size = TryScaledImageSize(*visuals_, images_.normal.Get()).value_or(Size{});
    // +Y is up from the right-middle anchor; the image hangs left of it.
    auto &root = canvas->AnchorNode(Anchor::MiddleRight);
    const float bottom = canvas->LogicalSize().height * 0.5F - Top - size.height;
    button_ = CreateSprite(root, {-RightMargin - size.width, bottom, size.width, size.height}, images_.normal.Get(),
                            "Gameplay.Skip");
}

bool GameplaySkipButton::Update(const InputState &input, const bool available, const std::uint32_t width,
                                const std::uint32_t height)
{
    if (!available)
    {
        Hide();
        return false;
    }
    if (!handle_ && !createFailed_)
        Create(width, height);
    if (button_ == nullptr)
        return false;
    if (!visible_)
        static_cast<void>(handle_.SetVisible(true));
    visible_ = true;
    const auto pointer = input.IsMouseInsideWindow()
                             ? MapScreenPointer({static_cast<float>(input.MousePositionX()),
                                                 static_cast<float>(input.MousePositionY())},
                                                {static_cast<float>(width), static_cast<float>(height)},
                                                *handle_.Get())
                             : std::nullopt;
    const bool over = pointer && button_->BoundsInCanvas().Contains(*pointer);
    if (over != hovered_)
    {
        hovered_ = over;
        const auto image = over && images_.hovered ? images_.hovered.Get() : images_.normal.Get();
        button_->GetComponent<SpriteVisualComponent>()->SetImage(image);
    }
    return over && input.WasMouseButtonPressed(MouseButton::Left);
}

void GameplaySkipButton::Hide() noexcept
{
    if (visible_)
        static_cast<void>(handle_.SetVisible(false));
    visible_ = false;
}

void GameplaySkipButton::OnResize(const std::uint32_t width, const std::uint32_t height)
{
    if (auto *canvas = handle_.Get())
        canvas->SetViewportSize({static_cast<float>(width), static_cast<float>(height)});
}

void GameplaySkipButton::Shutdown() noexcept
{
    visible_ = hovered_ = createFailed_ = false;
    button_.Reset();
    handle_.Reset();
    images_ = {};
}

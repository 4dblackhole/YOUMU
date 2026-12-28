#include "GameplayInputView.h"
#include "Presentation/SkinVisualComponent.h"
#include "GameplaySupport.h"

using namespace PhantomCore;

void GameplayInputView::Initialize(
    ScreenVisual2DManager& visuals, const SkinSetSelection& skin, Visual2DNode& inputPanel)
{
    Shutdown();
    const Size inputPanelSize = inputPanel.NodeSize();
    struct KeySpec
    {
        Rect bounds;
        Color baseColor;
        std::wstring_view image;
    };
    constexpr std::array<KeySpec, 4> keys{{
        {{16.0F, 68.0F, 39.0F, 70.0F}, InputKeyBaseColors[0], L"KeyButtonLeftKat"},
        {{68.0F, 92.0F, 39.0F, 70.0F}, InputKeyBaseColors[1], L"KeyButtonLeftDon"},
        {{120.0F, 92.0F, 39.0F, 70.0F}, InputKeyBaseColors[2], L"KeyButtonRightDon"},
        {{172.0F, 68.0F, 39.0F, 70.0F}, InputKeyBaseColors[3], L"KeyButtonRightKat"},
    }};

    keyLight_ = LeaseSkinImage(visuals, skin, InGameSkinAssetPath(skin, L"KeyLight"));
    keyPressFlash_ = LeaseSkinImage(visuals, skin, InGameSkinAssetPath(skin, L"KeyPressFlash"));
    keySubPressFlash_ = LeaseSkinImage(visuals, skin, InGameSkinAssetPath(skin, L"KeySubPressFlash"));
    const auto lightSize = ScaledImageSize(visuals, keyLight_.Get());
    const auto pressFlashSize = ScaledImageSize(visuals, keyPressFlash_.Get());
    const auto subPressFlashSize = ScaledImageSize(visuals, keySubPressFlash_.Get());
    // A flash is centred on its key and hidden until a press.
    const auto createFlash = [&inputPanel](const Rect &key, const Size size, const ImageHandle image,
                                           const char *const name, const int zIndex) -> Visual2DNode & {
        auto &flash = CreateSprite(inputPanel,
                                   {key.x - (size.width - key.width) * 0.5F, key.y - (size.height - key.height) * 0.5F,
                                    size.width, size.height},
                                   image, name);
        RequireComponent<SpriteVisualComponent>(flash).SetTint(KeyPressFlashColor);
        flash.SetVisible(false);
        flash.SetZIndex(zIndex);
        return flash;
    };
    for (std::size_t index = 0; index < keys.size(); ++index)
    {
        const Rect bounds{
            keys[index].bounds.x * InGameAssetScale,
            inputPanelSize.height - (keys[index].bounds.y + keys[index].bounds.height) * InGameAssetScale,
            keys[index].bounds.width * InGameAssetScale, keys[index].bounds.height * InGameAssetScale};
        auto &glow = CreateSprite(inputPanel,
                                                 {bounds.x - (lightSize.width - bounds.width) * 0.5F,
                                                  bounds.y - (lightSize.height - bounds.height) * 0.5F, lightSize.width,
                                                  lightSize.height},
                                                 keyLight_.Get(), "Input.Key.Glow");
        RequireComponent<SpriteVisualComponent>(glow).SetTint(keys[index].baseColor);
        glow.SetVisible(false);
        glow.SetZIndex(1);
        keyGlows_[index] = glow;

        keyFaces_[index] = LeaseSkinImage(visuals, skin, InGameSkinAssetPath(skin, keys[index].image));
        auto &face = CreateSprite(inputPanel, bounds, keyFaces_[index].Get(), "Input.Key.Face");
        RequireComponent<SpriteVisualComponent>(face).SetTint(keys[index].baseColor);
        face.SetZIndex(2);
        keyIndicators_[index] = face;

        keySubPressFlashes_[index].node =
            createFlash(bounds, subPressFlashSize, keySubPressFlash_.Get(), "Input.Key.SubPressFlash", 3);
        keyPressFlashes_[index].node =
            createFlash(bounds, pressFlashSize, keyPressFlash_.Get(), "Input.Key.PressFlash", 4);
    }
}

void GameplayInputView::Update(
    const ModeInputLayout& layout, const PlayKeyState &state, const double deltaSeconds)
{
    for (std::size_t index = 0; index < keyIndicators_.size(); ++index)
    {
        const auto &bindings = layout.bindings;
        if (index >= bindings.size() || bindings[index].keys.empty())
            continue;
        const auto &keys = bindings[index].keys;
        const auto auxiliary = std::span(keys).subspan(1);
        // An unassigned primary (0) never lights or flashes; auxiliary keys still light the key the same way.
        const PhysicalKey primary = keys.front();
        const bool primaryPressed = primary != 0 && state.held.Contains(primary);
        const bool secondaryPressed =
            std::ranges::any_of(auxiliary, [&state](auto key) { return key != 0 && state.held.Contains(key); });
        // Every assigned key lights the key identically. A press adds a flash: the first assigned key the
        // cross, any other the smaller light.
        const bool anyPressed = primaryPressed || secondaryPressed;
        const bool primaryPressedThisFrame = primary != 0 && state.pressed.Contains(primary);
        const bool secondaryPressedThisFrame =
            std::ranges::any_of(auxiliary, [&state](auto key) { return key != 0 && state.pressed.Contains(key); });
        const Color &faceColor = anyPressed ? InputKeyPressedColors[index] : InputKeyBaseColors[index];
        if (keyIndicators_[index] != nullptr)
        {
            RequireComponent<SpriteVisualComponent>(*keyIndicators_[index]).SetTint(faceColor);
        }
        if (keyGlows_[index] != nullptr)
        {
            auto &glow = RequireComponent<SpriteVisualComponent>(*keyGlows_[index]);
            glow.SetTint(InputKeyGlowColors[index]);
            keyGlows_[index]->SetVisible(anyPressed);
        }
        UpdateFlash(keyPressFlashes_[index], primaryPressedThisFrame, deltaSeconds);
        UpdateFlash(keySubPressFlashes_[index], secondaryPressedThisFrame, deltaSeconds);
    }
}

void GameplayInputView::UpdateFlash(KeyFlash &flash, const bool pressedNow, const double deltaSeconds)
{
    if (flash.node == nullptr)
        return;
    flash.remainingSeconds = pressedNow ? KeyPressFlashDurationSeconds
                                        : std::max(0.0, flash.remainingSeconds - std::max(deltaSeconds, 0.0));
    auto color = KeyPressFlashColor;
    color.alpha = static_cast<float>(flash.remainingSeconds / KeyPressFlashDurationSeconds);
    RequireComponent<SpriteVisualComponent>(*flash.node).SetTint(color);
    flash.node->SetVisible(flash.remainingSeconds > 0.0);
}

void GameplayInputView::Shutdown() noexcept
{
    keyIndicators_.fill({});
    keyGlows_.fill({});
    keyPressFlashes_.fill({});
    keySubPressFlashes_.fill({});
}

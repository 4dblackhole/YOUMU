#pragma once
#include "PhantomCore.h"
#include "App/AssetPaths.h"
// Here, not in a .cpp as ContractFailure.h asks: RequireComponent is a template and the helpers below are inline.
#include "Contract/ContractFailure.h"
#include "Mode/Submodules/PlaySessionTypes.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <optional>
#include <stdexcept>

constexpr std::array<PhantomCore::Color, 4> InputKeyBaseColors{{
    {0.04F, 0.57F, 0.81F, 1.0F},
    {0.92F, 0.07F, 0.11F, 1.0F},
    {0.92F, 0.07F, 0.11F, 1.0F},
    {0.04F, 0.57F, 0.81F, 1.0F},
}};
constexpr std::array<PhantomCore::Color, 4> InputKeyWeakColors{{
    {0.17F, 0.72F, 0.96F, 1.0F},
    {1.0F, 0.18F, 0.25F, 1.0F},
    {1.0F, 0.18F, 0.25F, 1.0F},
    {0.17F, 0.72F, 0.96F, 1.0F},
}};
// A pressed key is bright and saturated (UI-02): the weak colour lifted by 1.38 so that the key
// image's 72% grey brings it back to about the full colour. The red target channel clips at 1.
constexpr float InputKeyPressedGain = 1.38F;
constexpr std::array<PhantomCore::Color, 4> InputKeyPressedColors{{
    {InputKeyWeakColors[0].red * InputKeyPressedGain, InputKeyWeakColors[0].green * InputKeyPressedGain,
     InputKeyWeakColors[0].blue * InputKeyPressedGain, 1.0F},
    {InputKeyWeakColors[1].red * InputKeyPressedGain, InputKeyWeakColors[1].green * InputKeyPressedGain,
     InputKeyWeakColors[1].blue * InputKeyPressedGain, 1.0F},
    {InputKeyWeakColors[2].red * InputKeyPressedGain, InputKeyWeakColors[2].green * InputKeyPressedGain,
     InputKeyWeakColors[2].blue * InputKeyPressedGain, 1.0F},
    {InputKeyWeakColors[3].red * InputKeyPressedGain, InputKeyWeakColors[3].green * InputKeyPressedGain,
     InputKeyWeakColors[3].blue * InputKeyPressedGain, 1.0F},
}};
constexpr std::array<PhantomCore::Color, 4> InputKeyGlowColors{{
    {0.02F, 0.52F, 1.0F, 1.0F},
    {1.0F, 0.06F, 0.12F, 1.0F},
    {1.0F, 0.06F, 0.12F, 1.0F},
    {0.02F, 0.52F, 1.0F, 1.0F},
}};
constexpr float CanvasReferenceWidth = 1280.0F;
constexpr float CanvasReferenceHeight = 720.0F;
constexpr float InGameAssetScale = 2.0F / 3.0F;
constexpr float GearMargin = 20.0F;
constexpr float GearPadding = 4.0F;
constexpr float GearRightMargin = 0.0F;
constexpr double KeyPressFlashDurationSeconds = 0.1;
// White light without the Don/Kat ambient color; its alpha fades over the flash duration.
constexpr PhantomCore::Color KeyPressFlashColor{1.0F, 1.0F, 1.0F, 1.0F};
// A sixteenth note spans 85% of the normal head diameter at scroll 1x.
constexpr float SixteenthSpacingInHeadDiameters = 0.85F;
constexpr RhythmDuration MissedTravelDuration{220'000};
constexpr RhythmDuration FocusSuccessDuration{200'000};
constexpr float TwoPi = 6.28318530717958647692F;

// An in-game skin image's logical size (its native size at the 1080p scale), or nothing when no size is known: an
// empty image, or a renderer that reports none.
[[nodiscard]] inline std::optional<PhantomCore::Size> TryScaledImageSize(
    const PhantomCore::ScreenVisual2DManager &rendering,
    const PhantomCore::ImageHandle image)
{
    const PhantomCore::Size imageSize = rendering.GetImageSize(image).value_or(PhantomCore::Size{});
    if (imageSize.width <= 0.0F || imageSize.height <= 0.0F)
        return std::nullopt;
    return PhantomCore::Size{imageSize.width * InGameAssetScale, imageSize.height * InGameAssetScale};
}

// A play screen Canvas at the settings' 1280x720 design size and the given draw order, owned by `handle`.
// CreateOwnedCanvas throws rather than hand back an empty handle, so the Canvas is always there.
inline PhantomCore::Visual2DCanvas &CreatePlayCanvas(PhantomCore::ScreenVisual2DManager &visuals,
                                                     PhantomCore::ScreenCanvasHandle &handle,
                                                     const std::uint32_t zOrder = 0)
{
    handle = visuals.CreateOwnedCanvas({.zOrder = zOrder});
    return *handle.Get();
}

[[nodiscard]] inline PhantomCore::Size ScaledImageSize(
    const PhantomCore::ScreenVisual2DManager &rendering,
    const PhantomCore::ImageHandle image)
{
    const auto size = TryScaledImageSize(rendering, image);
    // The skin replaces an image that does not decode with its built-in one (SkinWarning), so every lease has a size.
    if (!size)
        FailContract("an in-game skin image has no native size");
    return *size;
}

template <typename ComponentType>
[[nodiscard]] inline ComponentType &RequireComponent(PhantomCore::Visual2DNode &node)
{
    ComponentType *const component = node.GetComponent<ComponentType>();
    // The play screen makes every node with its component, so a missing one is a programming error.
    if (component == nullptr)
        FailContract("a gameplay node is missing a component");
    return *component;
}

inline void SetColor(PhantomCore::Visual2DNode &node, const PhantomCore::Color color)
{
    PhantomCore::VisualStyle style{};
    style.normal = color;
    style.hovered = color;
    style.pressed = color;
    style.disabled = {color.red, color.green, color.blue, 0.25F};
    RequireComponent<PhantomCore::SpriteVisualComponent>(node).SetStyle(style);
}

[[nodiscard]] inline std::filesystem::path InGameSkinAssetPath(
    const SkinSetSelection &skin, const std::filesystem::path &file)
{
    return InGame(skin, file);
}

[[nodiscard]] inline std::wstring Utf8ToWide(const std::string_view value, const std::wstring_view invalidText)
{
    if (value.empty())
    {
        return {};
    }
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                           static_cast<int>(value.size()), nullptr, 0);
    if (length <= 0)
    {
        return std::wstring(invalidText);
    }
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                        static_cast<int>(value.size()), result.data(), length);
    return result;
}

#include "SkinVisualComponent.h"
#include "App/SkinSetSelection.h"
#include "Diagnostics/GameLog.h"
#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <variant>

using namespace PhantomCore;

SkinVisualComponent::SkinVisualComponent(ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                                         std::string scene,
                                         std::string key, VisualStyle base, float radius)
    : visuals_(visuals), skin_(skin), scene_(std::move(scene)), key_(std::move(key)), base_(base), radius_(radius)
{
}
void SkinVisualComponent::Configure(std::string key, std::string decoration)
{
    if (key_ != key)
        loaded_ = false;
    key_ = std::move(key);
    decoration_ = std::move(decoration);
    Refresh();
    Apply();
}
void SkinVisualComponent::UseImageOpacity()
{
    imageOpacity_ = true;
    Apply();
}
void SkinVisualComponent::KeepEnds(const float endShare)
{
    endShare_ = endShare;
    Apply();
}
void SkinVisualComponent::SetBaseStyle(const VisualStyle &style)
{
    base_ = style;
    Apply();
}
void SkinVisualComponent::Update(double)
{
    if (Refresh())
        Apply();
}
bool SkinVisualComponent::Refresh()
{
    const auto &skin = *skin_;
    if (loaded_ && revision_ == skin.Revision())
        return false;
    const bool sameSkin = revision_ == skin.Revision();
    auto shown = std::find_if(held_.begin(), held_.end(), [this](const KeyImages &held) { return held.key == key_; });
    if (!sameSkin || shown == held_.end())
    {
        const auto load = [&](const std::string &key) { return LeaseSkinImage(*visuals_, skin, skin.Image(scene_,
                key)); };
        KeyImages images{key_, load(key_), load(key_ + ".Hovered"), load(key_ + ".Pressed"), load(key_ + ".Disabled")};
        // Another skin's images leave once the new ones are taken; Apply puts the new ones on the sprite next.
        if (!sameSkin)
            held_.clear();
        held_.push_back(std::move(images));
        shown = std::prev(held_.end());
    }
    images_ = {};
    images_.normalImage = shown->normal.Get();
    images_.hoveredImage = shown->hovered.Get();
    images_.pressedImage = shown->pressed.Get();
    images_.disabledImage = shown->disabled.Get();
    revision_ = skin.Revision();
    loaded_ = true;
    return true;
}
void SkinVisualComponent::Apply()
{
    auto *sprite = Owner().GetComponent<SpriteVisualComponent>();
    if (!sprite)
        throw std::logic_error("A skin image binding requires a sprite component.");
    VisualStyle style = base_;
    const auto image = images_.normalImage;
    if (image)
    {
        style.normalImage = image;
        style.hoveredImage = images_.hoveredImage ? images_.hoveredImage : image;
        style.pressedImage = images_.pressedImage ? images_.pressedImage : image;
        style.disabledImage = images_.disabledImage ? images_.disabledImage : image;
        // Keep the authored RGB instead of multiplying it by the default
        // panel color. A plain binding still applies the base style's opacity.
        // A part image is drawn as authored; only a disabled part without its own image is dimmed.
        const float disabledPart = images_.disabledImage ? 1.0F : 0.45F;
        style.normal = {1, 1, 1, imageOpacity_ ? 1.0F : base_.normal.alpha};
        style.hovered = {1, 1, 1, imageOpacity_ ? 1.0F : base_.hovered.alpha};
        style.pressed = {1, 1, 1, imageOpacity_ ? 1.0F : base_.pressed.alpha};
        style.disabled = {1, 1, 1, imageOpacity_ ? disabledPart : base_.disabled.alpha};
    }
    sprite->SetStyle(style);
    sprite->SetCornerRadius(image ? 0.0F : radius_);
    if (endShare_ > 0)
    {
        // The ends follow the skin's own picture, whatever its size.
        ImageSlices slices{};
        if (const auto size = image ? visuals_->GetImageSize(image) : std::nullopt)
            slices = {size->height * endShare_, size->height * endShare_, *size};
        sprite->SetSlices(slices);
    }
    if (!decoration_.empty())
        for (const auto &child : Owner().Children())
            if (child->Name() == decoration_)
                child->SetVisible(!image);
}
void BindSkinImage(Visual2DNode &node, ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                   std::string scene, std::string key, std::string decoration)
{
    auto *binding = node.GetComponent<SkinVisualComponent>();
    if (!binding)
    {
        const auto *sprite = node.GetComponent<SpriteVisualComponent>();
        if (!sprite)
            throw std::logic_error("A skin image binding requires a sprite component.");
        binding = &node.AddComponent<SkinVisualComponent>(visuals, skin, std::move(scene), key, sprite->Style(),
                                                          sprite->CornerRadius());
    }
    binding->Configure(std::move(key), std::move(decoration));
}
void BindSkinPart(Visual2DNode &node, ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                  std::string scene, std::string key)
{
    BindSkinImage(node, visuals, skin, std::move(scene), std::move(key));
    node.GetComponent<SkinVisualComponent>()->UseImageOpacity();
}
ImageLease LeaseSkinImage(ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                          const std::filesystem::path &path)
{
    if (path.empty())
        return {};
    auto leased = visuals.TryLeaseImage(path);
    if (auto *const image = std::get_if<ImageLease>(&leased))
        return std::move(*image);
    // The Default Skin is looked up only for a file that failed: most images decode, and some callers lease per note.
    const std::filesystem::path fallback = skin.DefaultImageFor(path);
    if (!fallback.empty())
    {
        auto defaulted = visuals.TryLeaseImage(fallback);
        if (auto *const image = std::get_if<ImageLease>(&defaulted))
            return std::move(*image);
    }
    game_log::Write("skin image not loaded: " + game_log::ToUtf8(path.wstring()) + ": " +
                    std::get<std::string>(leased));
    return {};
}

void SkinImageCache::Refresh(ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                             const std::filesystem::path &path)
{
    if (path_ == path)
        return;
    image_ = LeaseSkinImage(visuals, skin, path);
    path_ = path;
}

void SkinImageCache::Reset() noexcept
{
    image_.Reset();
    path_.reset();
}

void SetSkinBaseStyle(Visual2DNode &node, const VisualStyle &style)
{
    if (auto *binding = node.GetComponent<SkinVisualComponent>())
        binding->SetBaseStyle(style);
    else if (auto *sprite = node.GetComponent<SpriteVisualComponent>())
        sprite->SetStyle(style);
    else
        throw std::logic_error("A skin style requires a sprite component.");
}

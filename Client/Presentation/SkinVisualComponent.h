#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include <filesystem>
#include <string>
#include <vector>

// A node owns its skin binding. Removing a virtualized song card also
// removes the binding; no external registry keeps dead node references.
class SkinVisualComponent final : public PhantomCore::Visual2DComponent
{
  public:
    // skin: the game client's selection; it outlives every node (Scenes go before the client's members).
    SkinVisualComponent(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin, std::string scene,
                        std::string key, PhantomCore::VisualStyle base, float radius);
    void Configure(std::string key, std::string decoration = {});
    // The image carries its designed opacity; the fallback colour's alpha applies only without it.
    void UseImageOpacity();
    void SetBaseStyle(const PhantomCore::VisualStyle &style);
    void Update(double elapsedSeconds) override;

  private:
    bool Refresh();
    void Apply();
    PhantomCore::ScreenVisual2DManager &visuals_;
    const SkinSetSelection &skin_;
    std::string scene_, key_, decoration_;
    PhantomCore::VisualStyle base_, images_;
    // The leased images (normal, hovered, pressed, disabled) of each key this node showed with the current skin, so
    // a node that switches keys (the jacket frame) does not read them again. The component lives on the node that
    // draws them, so they end with the node; a skin change takes the new images before these end.
    struct KeyImages
    {
        std::string key;
        PhantomCore::ImageLease normal, hovered, pressed, disabled;
    };
    std::vector<KeyImages> held_;
    float radius_{};
    std::uint64_t revision_{};
    bool loaded_{};
    bool imageOpacity_{};
};
void BindSkinImage(PhantomCore::Visual2DNode &node, PhantomCore::ScreenVisual2DManager &visuals,
                   const SkinSetSelection &skin, std::string scene, std::string key, std::string decoration = {});
// Binds a part whose image already carries its designed opacity. The fallback colour, alpha
// included, is used only when no image is found; with BindSkinImage a translucent fallback
// would thin a translucent image a second time. A disabled part without its own image is dimmed.
void BindSkinPart(PhantomCore::Visual2DNode &node, PhantomCore::ScreenVisual2DManager &visuals,
                  const SkinSetSelection &skin, std::string scene, std::string key);
// Dynamic selection styles update the saved procedural default as well.
void SetSkinBaseStyle(PhantomCore::Visual2DNode &node, const PhantomCore::VisualStyle &style);
// The image of a skin path, or the Default Skin's image of the same name when the file does not decode (a broken file
// in a user skin); empty when neither decodes. RegisterSkinImage uses the frozen registration (the image stays until
// the end of the run); LeaseSkinImage returns a lease.
[[nodiscard]] PhantomCore::ImageHandle RegisterSkinImage(PhantomCore::ScreenVisual2DManager &visuals,
                                                         const SkinSetSelection &skin, const std::filesystem::path &path);
[[nodiscard]] PhantomCore::ImageLease LeaseSkinImage(PhantomCore::ScreenVisual2DManager &visuals,
                                                     const SkinSetSelection &skin, const std::filesystem::path &path);

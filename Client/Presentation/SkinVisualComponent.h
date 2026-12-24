#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include <filesystem>
#include <optional>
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
    // The image's left and right ends, each endShare of its height wide, keep their shape (a slanted end keeps its
    // angle) and only the middle stretches; 0 stretches the whole image. A colour fill without an image is not sliced.
    void KeepEnds(float endShare);
    void SetBaseStyle(const PhantomCore::VisualStyle &style);
    void Update(double elapsedSeconds) override;

  private:
    bool Refresh();
    void Apply();
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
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
    float endShare_{};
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
// A lease of a skin path's image, or of the Default Skin's image of the same name when the file cannot be read (a
// broken file in a user skin). The lease and its size are there at once; the image draws once the renderer has read
// it. Empty when neither file opens (the game log gets a line) or the path is empty; it never throws for a file, so a
// screen shows what it can. A file that opens and then reads in neither skin keeps its lease and draws nothing (the
// engine's log line names it).
[[nodiscard]] PhantomCore::ImageLease LeaseSkinImage(PhantomCore::ScreenVisual2DManager &visuals,
                                                     const SkinSetSelection &skin, const std::filesystem::path &path);

// The image of the skin path last asked for, for an owner that makes its nodes again and again (a list's rows). It
// leases (LeaseSkinImage) only when the path changes, as after a skin change, so a path that decodes neither in the
// skin nor in the Default Skin is not read and logged again for every row; its image stays empty.
class SkinImageCache final
{
  public:
    // Takes path's image unless path is the one held; the previous image ends once the new one is taken, so the
    // caller makes its new nodes after removing the ones that drew it.
    void Refresh(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                 const std::filesystem::path &path);
    [[nodiscard]] PhantomCore::ImageHandle Image() const noexcept { return image_.Get(); }
    // Ends the image; the next Refresh leases again.
    void Reset() noexcept;

  private:
    std::optional<std::filesystem::path> path_; // None before the first Refresh and after Reset.
    PhantomCore::ImageLease image_;
};

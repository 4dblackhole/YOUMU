#pragma once
#include "EditorStage.h"
#include "EditorSupport.h"
#include "EditorTextCache.h"
#include "EditorVisual.h"
#include "Modes/IEditorMode.h"
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Text placement for the editor's own captions. Rectangles are in the surface's space; the text is centred vertically
// in its rectangle.
struct EditorTextStyle
{
    float size{14};
    PhantomCore::Color color{editor_ui::Ink};
    PhantomCore::TextAlignment alignment{PhantomCore::TextAlignment::Leading};
    std::uint16_t weight{700};
    bool number{};
};

// A drawn area of the editor on one node, redrawn as one: what was drawn, its press areas, and the images and texts the
// shown packets keep. A part of the screen that changes by its own numbers (EditorRevisionWatch) has its own surface,
// so its redraw leaves the others as they are. Rectangles are in the surface's space from its top-left; the node stands
// at the space's centre.
class EditorSurface final : public IEditorModeDrawing
{
  public:
    // skin, fonts: the game client's, which outlive every Scene and the surfaces they own.
    // displayValues: the workspace's, which outlives the surfaces its views own.
    EditorSurface(const SkinSetSelection &skin, const UiFonts &fonts, EditorDisplayValues &displayValues) noexcept
        : skin_(skin), texts_(fonts), displayValues_(displayValues)
    {
    }
    EditorSurface(const EditorSurface &) = delete;
    EditorSurface &operator=(const EditorSurface &) = delete;

    // node: of the owner's Canvas, which outlives the surface's use of it. Detach before the Canvas goes: it drops what
    // the node draws and the images with it.
    void Attach(PhantomCore::ScreenVisual2DManager &visuals, PhantomCore::Visual2DNode &node);
    void Detach() noexcept;
    // The space's size, the device pixels of one of its units, and what a mode is lent to draw in it.
    void SetSpace(PhantomCore::Size size, float pixelScale);
    void SetAreas(EditorModeAreas areas) { areas_ = std::move(areas); }

    // One redraw: Begin drops what was drawn and the press areas; End publishes the new ones. The images and texts of
    // the last redraw stay until End, so the same ones are not read again.
    void Begin();
    void End();
    // Ends the leases the shown redraw holds of the file at path before the next redraw, which then reads the file
    // again (a picture written again under the same name). Between redraws only.
    void ForgetImage(const std::filesystem::path &path);
    // The action of the topmost press area under point, in the surface's space.
    [[nodiscard]] std::optional<EditorAction> ActionAt(const PhantomCore::Point point) const
    {
        return stage_.ActionAt(point);
    }
    [[nodiscard]] PhantomCore::Rect ToNode(PhantomCore::Rect r) const noexcept;

    void Label(PhantomCore::Rect r, std::wstring text, const EditorTextStyle &style);
    // The content Label draws for the text and style, for a packet the caller adds to its own visual in this redraw.
    [[nodiscard]] PhantomCore::TextContentHandle SharedText(std::wstring_view text, const EditorTextStyle &style);
    void Icon(PhantomCore::Rect r, std::wstring_view name, PhantomCore::Color tint);
    void Control(PhantomCore::Rect r, EditorAction action) { stage_.Region(r, std::move(action)); }
    // A rect in the node's own coordinates (the letterbox bands outside the space).
    void Band(const PhantomCore::Rect r, const PhantomCore::Color color) { stage_.Visual().AddRectangle(r, color, 0); }

    // IEditorModeDrawing
    [[nodiscard]] EditorModeAreas Areas() const noexcept override { return areas_; }
    [[nodiscard]] const SkinSetSelection &Skin() const noexcept override { return *skin_; }
    [[nodiscard]] EditorDisplayValues &DisplayValues() noexcept override { return displayValues_; }
    [[nodiscard]] float PixelScale() const noexcept override { return pixelScale_; }
    void Box(PhantomCore::Rect r, PhantomCore::Color color, float radius = 0) override;
    void Text(PhantomCore::Rect r, std::wstring text, float size = 20,
              PhantomCore::Color color = editor_ui::Ink) override;
    // Keeps the first reason for the owner, which hands it to the view's build (TakeFailure).
    void FailBuild(EditorMessage reason) override
    {
        if (!failure_)
            failure_ = std::move(reason);
    }
    [[nodiscard]] std::optional<EditorMessage> TakeFailure() noexcept
    {
        return std::exchange(failure_, std::nullopt);
    }
    void Image(PhantomCore::Rect r, const std::filesystem::path &path, PhantomCore::Color tint) override;
    void TurnedImage(PhantomCore::Rect r, const std::filesystem::path &path, PhantomCore::Color tint,
                     std::uint8_t quarterTurns) override;
    [[nodiscard]] std::optional<PhantomCore::Size> SkinImageSize(const std::filesystem::path &path) override;
    void CoveredThumbnail(PhantomCore::Rect r, const std::filesystem::path &image, PhantomCore::Point offset,
                          PhantomCore::Color tint) override;
    void Region(PhantomCore::Rect r, std::function<void()> action) override;

  private:
    std::optional<EditorMessage> failure_;
    // A file image a redraw drew (the chart BG, the skin images; an empty lease for a skin image that did not load) and
    // its lease.
    struct DrawnImage
    {
        std::filesystem::path path;
        std::uint32_t step{};
        PhantomCore::ImageLease image;
    };
    // The image a redraw leased for path at a fit step; none when that redraw did not ask for it.
    [[nodiscard]] static const DrawnImage *Find(const std::vector<DrawnImage> &images,
                                                const std::filesystem::path &path, std::uint32_t step);
    void DrawImage(PhantomCore::Rect r, PhantomCore::ImageHandle image, PhantomCore::Color tint,
                   std::uint8_t quarterTurns = 0);

    // The image of path read for fit, leased for the redraw under way.
    [[nodiscard]] PhantomCore::ImageHandle Lease(const std::filesystem::path &path, PhantomCore::ImageFit fit);
    // A skin image (LeaseSkinImage) leased for the redraw under way; empty when neither it nor the Default Skin's
    // decodes, and then not tried again while the shown redraw lacks it.
    [[nodiscard]] PhantomCore::ImageHandle LeaseSkin(const std::filesystem::path &path);

    PhantomCore::Borrowed<const SkinSetSelection> skin_; // The game client's (see the constructor).
    // The game's, from Attach until Detach.
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    EditorStage stage_; // On the node given to Attach.
    EditorTextCache texts_;
    // style-allow(reference-member): domain type: no anchor (the workspace's, see the constructor)
    EditorDisplayValues &displayValues_;
    EditorModeAreas areas_;
    PhantomCore::Size space_{};
    float pixelScale_{1};
    // The shown packets keep drawing their images until the next redraw ends: shown_ are the shown redraw's leases,
    // drawing_ those of the one under way.
    std::vector<DrawnImage> shown_, drawing_;
};

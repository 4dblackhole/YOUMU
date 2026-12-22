#pragma once
#include "../EditorPreviewPlay.h"
#include "App/SkinSetSelection.h"
#include "Presentation/Gameplay/GameplayGearView.h"
#include "Presentation/Gameplay/PlayBackground.h"
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include "Texts/TextCatalog.h"
#include "Presentation/UiCanvas.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

// How the play screen shows the chart's BG, as the play options and the chart set it.
struct EditorPreviewLook
{
    std::optional<std::filesystem::path> background; // The chart's BG file; none without one.
    // When the BG file was written: a picture written again under the same name is read again.
    std::optional<std::filesystem::file_time_type> backgroundWritten;
    PhantomCore::Point backgroundOffset{};             // In play screen units (YMP).
    int backgroundBrightness{100};                     // Percent (Option.ini).
    int keyBeamOpacity{100};                           // Percent (Option.ini).
};

// Compose's Preview: the play screen's 1280x720 scaled down into a 16:9 picture that cuts off what lies outside it,
// with dark bands beside it. It shows what the play screen shows of the chart at the editor's time, with the play
// screen's own parts: its BG (cover, offset and brightness), its gear (GameplayGearView) and the session
// EditorPreviewPlay steps there. Score, accuracy, HP, progress and judgement words are not shown.
class EditorPreviewPane final
{
  public:
    static constexpr PhantomCore::Size ScreenSize = ui_canvas::ReferenceSize;

    // skin, fonts, workers: the game client's, which outlive every Scene.
    EditorPreviewPane(const SkinSetSelection &skin, const UiFonts &fonts, ChartLoadWorkers &workers) noexcept
        : skin_(skin), gear_(skin, fonts), play_(workers)
    {
    }
    EditorPreviewPane(const EditorPreviewPane &) = delete;
    EditorPreviewPane &operator=(const EditorPreviewPane &) = delete;

    // parent: a node of canvas, which outlives the pane's use of it (Shutdown before the Canvas goes); z: the pane's
    // layer among parent's children. rendering reads the chart's BG; none (offscreen tests) shows none.
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals,
                    PhantomCore::Borrowed<PhantomCore::Visual2DRenderSystem> rendering, const TextCatalog &texts,
                    PhantomCore::Visual2DCanvas &canvas, PhantomCore::Visual2DNode &parent, std::int32_t z);
    void Shutdown() noexcept;
    // column and picture in parent's coordinates; pixelScale: device pixels of one of parent's units.
    void Place(PhantomCore::Rect column, PhantomCore::Rect picture, float pixelScale);
    void SetVisible(bool visible);
    [[nodiscard]] bool Visible() const noexcept { return visible_; }
    // One frame while the pane shows: the play follows the document (EditorPreviewPlay::Watch) and the editor's time,
    // and the BG the look. mode: the play mode's id.
    void Update(const IEditorContext &state, std::string_view mode, const EditorPreviewLook &look, bool playing,
                double deltaSeconds);
    [[nodiscard]] EditorPreviewPlay &Play() noexcept { return play_; }
    [[nodiscard]] const EditorPreviewPlay &Play() const noexcept { return play_; }
    // The play screen's space; its origin is the screen's centre, like the play screen's own Canvas.
    [[nodiscard]] PhantomCore::Visual2DNode &Screen() const noexcept { return *screen_; }
    // The BG's node (tests).
    [[nodiscard]] const PhantomCore::Visual2DNode &Background() const noexcept { return *background_; }
    // Device pixels of one play screen unit.
    [[nodiscard]] float PixelScale() const noexcept { return pixelScale_; }

  private:
    void UpdateBackground(const EditorPreviewLook &look);
    void LayoutBackground();

    PhantomCore::Borrowed<const SkinSetSelection> skin_; // The game client's (see the constructor).
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<PhantomCore::Visual2DRenderSystem> rendering_;
    // On the Canvas: the column's dark fill, the picture that clips and the scaled screen in it, and the BG with the
    // black backdrop it leaves uncovered.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> column_, picture_, screen_, backdrop_, background_;
    // The gear's images, leased before it is made (GameplayGearView::LeaseImages); empty when one has no size, and
    // the gear is then not made.
    std::vector<PhantomCore::ImageLease> gearImages_;
    GameplayGearView gear_;
    EditorPreviewPlay play_;
    // The BG read for the file the look names; it is read again when the file or its write time changes.
    std::optional<PlayBackground> backgroundRead_;
    std::optional<std::filesystem::path> backgroundFile_;
    std::optional<std::filesystem::file_time_type> backgroundWritten_;
    PhantomCore::Point backgroundOffset_{};
    float brightness_{1};
    float pixelScale_{1};
    PhantomCore::Size picturePixels_{};
    bool visible_{true};
};

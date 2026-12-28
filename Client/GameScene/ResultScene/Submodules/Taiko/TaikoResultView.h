#pragma once
#include "GameScene/ResultScene/Submodules/IResultView.h"
#include "Presentation/ExportProgressView.h"
#include "Presentation/LiveWindow.h"
#include "Taiko/Results/TaikoPlayResult.h"
#include "TaikoResultLayout.h"
#include "TaikoResultRing.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiKit.h"
#include "Texts/TextCatalog.h"
#include <string>
#include <vector>
namespace taiko_result_ui
{
    struct GraphData;
}
// Redesigned result screen (UI-02): banner, left HP/summary/judgement column,
// centre rank ring with the judgement share, right Timing graphs and a bottom bar.
class TaikoResultView final : public IResultView
{
  public:
    // skin, theme: the game client's, which outlive every Scene and the views they own.
    TaikoResultView(const TaikoPlayResult &result, PhantomCore::ScreenVisual2DManager &visuals,
                    const TextCatalog &texts, const SkinSetSelection &skin, const UiTheme &theme,
                    ResultViewContext context = {});
    ~TaikoResultView() override;
    void Initialize(const PhantomCore::EngineServices &services) override;
    void SetVisible(bool visible) noexcept override;
    std::optional<ResultCommand::Any> Update(const PhantomCore::InputState &input, double deltaSeconds) override;
    void ShowExport(std::optional<double> progress) override;
    void OnResize(std::uint32_t width, std::uint32_t height) override;
    void Shutdown() noexcept override;

  private:
    struct TextStyle
    {
        float size{13};
        std::uint16_t weight{400};
        PhantomCore::Color color{ui_colors::theme::Ink};
        PhantomCore::TextAlignment alignment{PhantomCore::TextAlignment::Leading};
    };
    void Build();
    void LoadAssets();
    void BuildBackground();
    void BuildSongBanner(PhantomCore::Visual2DNode &root);
    void BuildSummary(PhantomCore::Visual2DNode &root);
    void BuildHpGraph(PhantomCore::Visual2DNode &root);
    void BuildJudgements(PhantomCore::Visual2DNode &root);
    void BuildGroups(PhantomCore::Visual2DNode &root);
    void BuildHero(PhantomCore::Visual2DNode &root);
    void BuildOptions(PhantomCore::Visual2DNode &root);
    void BuildGraphs(PhantomCore::Visual2DNode &root);
    void BuildTimingStatistics(PhantomCore::Visual2DNode &root);
    // Shows rectangles that stay as they are (a graph, the judgement ring) as one image, drawn once: they are thousands,
    // and the screen draws every frame. `area` is the part of the content root (Y up) they lie in. Without an image (no
    // texture for it) the node draws the rectangles themselves.
    void ShowDrawnOnce(PhantomCore::Visual2DNode &root, PhantomCore::Rect area,
                       std::vector<PhantomCore::RectanglePrimitive> rectangles, std::string name);
    // Physical pixels of one unit of the content root.
    [[nodiscard]] float PixelsPerUnit() const noexcept;
    void BuildGraphLabels(PhantomCore::Visual2DNode &root, const taiko_result_ui::GraphData &data);
    void BuildActions(PhantomCore::Visual2DNode &root);
    // The export button and, in its place while a video is made, how far it is and the cancel button.
    void BuildExport(PhantomCore::Visual2DNode &root, PhantomCore::Rect bounds);
    void UpdateRingTooltip(std::optional<PhantomCore::Point> pointer);
    // Puts the percent sign right after the accuracy number once the renderer has measured it.
    void PlaceAccuracyPercent();
    // Writes the slice's judgement, count and share into the tooltip's caption; returns the tooltip width.
    float WriteRingTooltipText(PhantomCore::Visual2DNode &tooltip, const taiko_result_ui::RingSlice &slice,
                               float height) const;
    // Registers a shared tooltip hint; the node starts taking the pointer if it did not.
    void Hint(PhantomCore::Visual2DNode &node, PhantomCore::TooltipContent text);
    // Latin captions and user text. The face follows the string (Nunito or Noto Sans KR).
    PhantomCore::Visual2DNode &Label(PhantomCore::Visual2DNode &root, PhantomCore::Rect designBounds,
                                       std::wstring text, TextStyle style);
    // Numbers use the condensed numeric face; italic is the default numeric look.
    PhantomCore::Visual2DNode &NumberLabel(PhantomCore::Visual2DNode &root, PhantomCore::Rect designBounds,
                                             std::wstring text, TextStyle style, bool italic = true);
    PhantomCore::Visual2DNode &Fill(PhantomCore::Visual2DNode &root, PhantomCore::Rect designBounds,
                                      PhantomCore::Color color, std::string name = "Result.Fill");
    PhantomCore::Visual2DNode &Image(PhantomCore::Visual2DNode &root, PhantomCore::Rect designBounds,
                                       PhantomCore::ImageHandle image, std::string name,
                                       PhantomCore::Color tint = {1, 1, 1, 1});
    PhantomCore::Visual2DNode &Button(PhantomCore::Visual2DNode &root, PhantomCore::Rect designBounds,
                                        std::string name, std::wstring title, float fontSize,
                                        PhantomCore::Color textColor, PhantomCore::ImageHandle icon,
                                        float contentLeft);
    void ProcessPointer(const PhantomCore::InputState &input);
    const TaikoPlayResult &result_;
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    // The game client's; it outlives the view (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiTheme> theme_;         // The same; its fonts are the view's faces.
    ResultViewContext context_;
    // The view's images, leased in LoadAssets and ended in Shutdown after the Canvas whose sprites draw them; declared
    // before the Canvas handle. Option tiles (Result/Options): a white tile the game tints and white line icons.
    struct OptionImages
    {
        PhantomCore::ImageLease tile, accelerate, mirror, random, judgeLevel, scrollSpeed, ignoreScrollEffects,
            maxStrokes;
    };
    struct Images
    {
        PhantomCore::ImageLease sky, leftScrim, rightScrim, banner, bottomBar, modeBadge, modeIcon;
        PhantomCore::ImageLease rankRing, rankImage;
        OptionImages options;
        PhantomCore::ImageLease backIcon, exportIcon, cancelIcon, replayIcon, retryIcon, creatorIcon;
        PhantomCore::ImageLease chartBackground; // The chart's own background; empty when it does not load.
        std::vector<PhantomCore::ImageLease> drawnOnce; // ShowDrawnOnce's, made again by each Build.
    };
    Images images_;
    std::optional<PhantomCore::Size> chartBackgroundSize_; // None without a chart BG.
    PhantomCore::ScreenCanvasHandle canvasHandle_;
    // canvasHandle_'s; Shutdown forgets it before releasing it.
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Visual2DInputRouter router_;
    std::optional<PhantomCore::Tooltip> tooltip_; // On canvasHandle_'s Canvas, from Initialize until Shutdown.
    PhantomCore::NodeId contentId_{}, backId_{}, retryId_{}, replayId_{}, exportId_{};
    PhantomCore::NodeId backdropId_{}, backgroundId_{}, frameId_{}, tooltipId_{};
    // The progress shown in place of the export button; Build makes the nodes again.
    std::optional<double> exportProgress_;
    ExportProgressView exportView_;
    taiko_result_ui::layout::Columns columns_{};
    taiko_result_ui::JudgementRing ring_;
    // Content root placement: Canvas position of its bottom-left corner and its scale.
    PhantomCore::Point contentOrigin_{};
    float contentScale_{1};
    // The ring slice under the pointer and its tooltip's width; Build forgets it, so a language change rewrites the text.
    struct HoveredSlice
    {
        std::size_t judgement{};
        float width{};
    };
    std::optional<HoveredSlice> hoveredSlice_;
    std::uint64_t textRevision_{};
    PhantomCore::NodeId accuracyNumberId_{}, accuracyPercentId_{};
    std::optional<float> percentPlacedFor_; // The number width the sign was last placed for; Build forgets it.
    LiveWindow window_;
};

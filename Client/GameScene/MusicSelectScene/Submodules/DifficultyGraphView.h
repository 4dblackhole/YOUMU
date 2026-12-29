#pragma once
#include "DifficultyRules.h"
#include "PhantomCore.h"
#include "Presentation/DrawnOnce.h"
#include "Presentation/UiTheme.h"
#include "Texts/TextCatalog.h"
#include <array>
#include <cstddef>
#include <string>
#include <vector>

// The difficulty panel's graph of one way of playing: its physical, reading and total value over the chart, with their
// names above, the time under it and the values at its right. Without a graph only the empty axes stand. The Canvas
// owns the nodes.
class DifficultyGraphView final
{
  public:
    static constexpr std::size_t LineCount = 3;

    // theme outlives the view; body is the panel's on canvas, which goes after the view. visuals may be null (tests).
    DifficultyGraphView(const UiTheme &theme, PhantomCore::Visual2DCanvas &canvas, PhantomCore::Visual2DNode &body,
                        PhantomCore::ScreenVisual2DManager *visuals);
    void RefreshTexts(const TextCatalog &texts);
    // area: from the body's top left. columnWidth: the Canvas length of one pixel of the window, which one step of the
    // lines is wide. Show draws for them.
    void Layout(PhantomCore::Rect area, float columnWidth);
    void SetVisible(bool visible);
    // graph may be null; the values are shown on scale.
    void Show(std::wstring style, const DifficultyGraph *graph, const DifficultyRules &rules, DifficultyScale scale);
    // Lets the lines and their image go; the next Show draws them again.
    void Clear() noexcept;

  private:
    // The plot inside the area, from its bottom left, and what its edges stand for.
    struct Axes
    {
        PhantomCore::Rect plot;
        double firstSecond{}, lastSecond{1};
        double top{1};
    };
    [[nodiscard]] Axes AxesOf(const DifficultyGraph &graph, const DifficultyRules &rules, DifficultyScale scale) const;
    [[nodiscard]] PhantomCore::Rect PlotArea() const;
    void LabelTimes(const Axes &axes);
    // One grid line for each value step, and its number beside it.
    void MarkValues(const Axes &axes, std::vector<PhantomCore::RectanglePrimitive> &rectangles);
    void AddLabel(std::vector<PhantomCore::Borrowed<PhantomCore::Visual2DNode>> &labels, const char *name,
                  PhantomCore::TextAlignment alignment);
    // Draws these in place of the ones drawn before, unless they are the same ones in the same place.
    void Draw(std::vector<PhantomCore::RectanglePrimitive> rectangles);

    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::Borrowed<const PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> body_, area_, style_;
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, LineCount> swatches_, names_;
    std::vector<PhantomCore::Borrowed<PhantomCore::Visual2DNode>> times_, values_; // Hidden past the ones in use.
    // What the lines were drawn from: the rectangles, and where the area stood on the Canvas and its pixels.
    struct Source
    {
        std::vector<PhantomCore::RectanglePrimitive> rectangles;
        PhantomCore::Rect place;
        float pixelScale{};
        [[nodiscard]] bool operator==(const Source &other) const;
    };
    Source source_;
    DrawnOnce drawn_; // Without a node while nothing is drawn.
    float columnWidth_{1};
};

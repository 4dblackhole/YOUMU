#pragma once
#include "PhantomCore.h"
#include "Taiko/Results/TaikoPlayResult.h"
namespace taiko_result_ui
{
    struct GraphData
    {
        std::vector<PhantomCore::RectanglePrimitive> rectangles;
        double halfRangeMilliseconds{100};
        double startSeconds{}, endSeconds{};
        std::size_t maximumBinCount{};
    };
    GraphData BuildGraphs(const TaikoPlayResult &result, PhantomCore::Rect scatter,
                          PhantomCore::Rect histogram, float minimumBarWidth = 1.0F);
    // Two rectangles at most for each columnWidth of the plot (the Canvas length of one physical pixel), however long the
    // recording is.
    std::vector<PhantomCore::RectanglePrimitive> BuildHpCurve(const PlayResultSummary &result, PhantomCore::Rect plot,
                                                              float columnWidth = 1.0F);
} // namespace taiko_result_ui

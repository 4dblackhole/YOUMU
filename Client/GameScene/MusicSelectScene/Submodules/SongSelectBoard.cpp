#include "SongSelectBoard.h"
#include "SongBackgroundPreview.h"
#include <string_view>
#include <utility>

using namespace PhantomCore;

using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;
    using NodeRef = std::reference_wrapper<Visual2DNode>;

    Visual2DNode &CreateBoard(Visual2DCanvas &canvas, std::string name)
    {
        auto &board = canvas.CreateNode(Anchor::Center, std::move(name));
        board.SetPivot({0.5F, 0.5F});
        board.SetSize(layout::CanvasSize);
        board.SetPosition({0.0F, 0.0F});
        return board;
    }

    // The screen's own background, then the chart's picture over it.
    Visual2DNode &CreateBackground(Visual2DNode &board, const SongSelectUi &ui, SongBackgroundPreview &artwork)
    {
        auto &background =
            CreatePanel(board, {0.0F, 0.0F, layout::CanvasSize.width, layout::CanvasSize.height}, "Background");
        ApplyFlatStyle(background, CanvasBlue);
        SetCornerRadius(background, 0.0F);
        BindSkinImage(background, *ui.visuals, *ui.skin, "MusicSelect", "Background");
        artwork.CreateBackground(board);
        return background;
    }

    Visual2DNode &CreateSheetPart(Visual2DNode &board, const SongSelectUi &ui, const char *name,
                                  const std::string_view key, const Color fallback)
    {
        auto &part = CreatePanel(board, {}, name);
        ApplySkinPart(part, *ui.visuals, *ui.skin, key, fallback, 0.0F);
        return part;
    }

    // Bands outside the scaled 16:9 arrangement. They sit above the board and below every popup.
    std::array<NodeRef, 4> CreateLetterbox(Visual2DCanvas &canvas)
    {
        auto &frame = canvas.CreateNode(Anchor::Center, "SongSelect.Letterbox");
        frame.SetZIndex(5);
        const auto band = [&frame]() -> Visual2DNode & {
            auto &node = CreatePanel(frame, {}, "SongSelect.LetterboxBand");
            auto &visual = RequireComponent<SpriteVisualComponent>(node);
            visual.SetTint(theme::Letterbox);
            visual.SetCornerRadius(0.0F);
            node.SetVisible(false);
            return node;
        };
        return {band(), band(), band(), band()};
    }
} // namespace

// Song details and the song list share one sheet; the record column stays a window onto the chart BG. The
// editor's song select uses the same sheet without the record column.
SongSelectBoard::SongSelectBoard(Visual2DCanvas &canvas, std::string name, const SongSelectUi &ui,
                                 SongBackgroundPreview &artwork)
    : board_(CreateBoard(canvas, std::move(name))), background_(CreateBackground(*board_, ui, artwork)),
      sheetEdge_(CreateSheetPart(*board_, ui, "SheetEdge", "Panels.SheetEdge", {0.0F, 0.0F, 0.0F, 0.0F})),
      sheet_(CreateSheetPart(*board_, ui, "Sheet", "Panels.Sheet", theme::SurfaceSheet)),
      sheetExtension_(CreateSheetPart(*board_, ui, "SheetExtension", "Panels.Sheet", theme::SurfaceSheet)),
      columnRule_(CreatePanel(*board_, {}, "ColumnRule")), letterbox_(CreateLetterbox(canvas))
{
    // The image covers a 16:9 screen. A wider screen continues it with its right-most column.
    const float column = 1.0F / (layout::SheetImageWidth * 1.5F); // One source pixel at 1080p.
    RequireComponent<SpriteVisualComponent>(*sheetExtension_)
        .SetUvTransform({column, 1.0F}, {1.0F - column * 2.0F, 0.0F});
    sheetExtension_->SetVisible(false);
    ApplyFlatStyle(*columnRule_, theme::RuleStrong);
    SetCornerRadius(*columnRule_, 0.0F);
}

bool SongSelectBoard::SetShift(const float shift)
{
    if (shift_ == shift)
        return false;
    shift_ = shift;
    board_->SetPosition({shift_, 0.0F});
    return true;
}

void SongSelectBoard::Layout(const Size canvasSize, const SongSelectFrame &frame)
{
    const float height = layout::CanvasSize.height;
    // The board holds the 16:9-or-wider arrangement and is scaled as a whole on narrower screens.
    board_->SetSize({frame.width, height});
    board_->SetPosition({shift_, 0.0F});
    board_->Transform().SetScale(frame.scale, frame.scale, 1.0F);
    background_->SetBounds({0.0F, 0.0F, frame.width, height});
    LayoutLetterbox(canvasSize, frame);
    LayoutSheet(frame);
}

void SongSelectBoard::LayoutSheet(const SongSelectFrame &frame)
{
    const float height = layout::CanvasSize.height;
    sheetEdge_->SetBounds({layout::SheetEdgeLeft, 0.0F, layout::SheetEdgeWidth, height});
    sheet_->SetBounds({layout::SheetLeft, 0.0F, layout::SheetImageWidth, height});

    // Only a screen wider than 16:9 has room past the image.
    const float imageRight = layout::SheetLeft + layout::SheetImageWidth;
    const bool wider = frame.width > imageRight;
    sheetExtension_->SetVisible(wider);
    if (wider)
        sheetExtension_->SetBounds({imageRight, 0.0F, frame.width - imageRight, height});

    columnRule_->SetBounds(TopLeft({frame.list.x - 1.0F, frame.list.y + layout::ColumnRuleInset, 1.0F,
                                   frame.list.height - layout::ColumnRuleInset * 2.0F},
                                  height));
}

void SongSelectBoard::LayoutLetterbox(const Size canvasSize, const SongSelectFrame &frame)
{
    const float contentWidth = frame.width * frame.scale, contentHeight = layout::CanvasSize.height * frame.scale;
    const float vertical = (canvasSize.height - contentHeight) * 0.5F;
    const float horizontal = (canvasSize.width - contentWidth) * 0.5F;
    const std::array<Rect, 4> bands{
        Rect{-canvasSize.width * 0.5F, contentHeight * 0.5F, canvasSize.width, vertical},
        Rect{-canvasSize.width * 0.5F, -canvasSize.height * 0.5F, canvasSize.width, vertical},
        Rect{-canvasSize.width * 0.5F, -contentHeight * 0.5F, horizontal, contentHeight},
        Rect{contentWidth * 0.5F, -contentHeight * 0.5F, horizontal, contentHeight}};
    for (std::size_t i = 0; i < bands.size(); ++i)
    {
        Visual2DNode &band = letterbox_[i];
        const bool visible = bands[i].width > 0.01F && bands[i].height > 0.01F;
        band.SetVisible(visible);
        if (visible)
            band.SetBounds(bands[i]);
    }
}

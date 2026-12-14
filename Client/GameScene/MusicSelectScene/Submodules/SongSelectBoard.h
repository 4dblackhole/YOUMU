#pragma once
#include "SongSelectLayout.h"
#include "SongSelectUi.h"
#include <array>
#include <functional>
#include <string>

class SongBackgroundPreview;

// The board every part of song select stands on, the sheet under the details and the list, and the bands
// outside the scaled arrangement. The Canvas owns the nodes.
class SongSelectBoard final
{
  public:
    SongSelectBoard(PhantomCore::Visual2DCanvas &canvas, std::string name, const SongSelectUi &ui,
                    SongBackgroundPreview &artwork);
    // Scales the board to the Canvas and lays out the sheet and the bands.
    void Layout(PhantomCore::Size canvasSize, const song_select::SongSelectFrame &frame);
    // Moves the whole board right by shift (the open options drawer); true when it moved.
    bool SetShift(float shift);
    [[nodiscard]] PhantomCore::Visual2DNode &Node() noexcept { return *board_; }

  private:
    using NodeRef = std::reference_wrapper<PhantomCore::Visual2DNode>;
    void LayoutSheet(const song_select::SongSelectFrame &frame);
    void LayoutLetterbox(PhantomCore::Size canvasSize, const song_select::SongSelectFrame &frame);

    PhantomCore::Borrowed<PhantomCore::Visual2DNode> board_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> background_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> sheetEdge_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> sheet_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> sheetExtension_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> columnRule_;
    std::array<NodeRef, 4> letterbox_;
    float shift_{};
};

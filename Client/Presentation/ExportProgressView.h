#pragma once

#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include "Texts/TextCatalog.h"

#include <optional>
#include <string>

// How far an MP4 is, in place of the button that started it: the percent, a bar and a cancel button (x) at the right
// end. The nodes live under a node of the screen's Canvas, which owns them.
class ExportProgressView final
{
  public:
    // Places from the left edge of the button's bounds; the cancel button ends at its right edge.
    struct Layout
    {
        float percentLeft{}, percentSize{};
        float barLeft{}, barWidth{};
        float cancelWidth{};
    };
    // Makes the hidden nodes. cancelIcon stays the caller's lease. name starts every node's name.
    void Create(PhantomCore::Visual2DNode &parent, const UiFonts &fonts, const Layout &layout,
                PhantomCore::ImageHandle cancelIcon, const std::string &name);
    void SetBounds(PhantomCore::Rect bounds);
    // Shows this share (0..1), or hides it.
    void Show(std::optional<double> share, const TextCatalog &texts);
    [[nodiscard]] bool IsCancel(PhantomCore::NodeId source) const noexcept { return cancel_ && cancel_->Id() == source; }
    // Forgets the nodes before their Canvas or parent removes them.
    void Release() noexcept;

  private:
    Layout layout_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> root_, percent_, track_, fill_, cancel_, icon_;
};

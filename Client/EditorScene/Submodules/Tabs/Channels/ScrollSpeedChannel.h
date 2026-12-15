#pragma once
#include "BundleChannel.h"

// Speed: Scroll (YME Whole) and Note (YME Separate) as lines of their own, each a curve around 1x, and Overall, kept for
// the overall speed to come.
class ScrollSpeedChannel final : public BundleChannel
{
  public:
    ScrollSpeedChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept;
    // Scroll · Note · — at the cursor.
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor) const override;

  protected:
    void DrawLine(const ComposeGraph &band, std::size_t index) override;
};

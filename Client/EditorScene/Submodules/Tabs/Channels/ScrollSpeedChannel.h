#pragma once
#include "BundleChannel.h"

// Speed: Scroll (#ScrollSpeed), Note (#NoteSpeed) and Overall (#OverallSpeed) as lines of their own, each a curve
// around 1x.
class ScrollSpeedChannel final : public BundleChannel
{
  public:
    ScrollSpeedChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept;
    // Each line's speed at the cursor.
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor, std::size_t line) const override;

  protected:
    void DrawLine(const ComposeGraph &band, std::size_t index) override;
};

#pragma once
#include "SongSelectUi.h"

// Import from osu! at the top of the editor's left column (where the game's song select has records).
// The Canvas owns the nodes.
class OsuImportButton final
{
  public:
    OsuImportButton(PhantomCore::Visual2DNode &board, const SongSelectUi &ui);
    void RefreshTexts();
    [[nodiscard]] bool IsClick(const PhantomCore::Action &action) const noexcept;

  private:
    const SongSelectUi ui_;
    PhantomCore::ImageLease icon_; // The folder icon's image (see MusicSelectView::Parts).
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> button_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> label_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> help_;
};

#pragma once
#include "PhantomCore.h"
#include "Texts/TextCatalog.h"
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

// The right-click menu of a song card or difficulty row: a navy plate at the pointer with one row
// per item. It stays above the song list until an item is chosen, a
// press lands elsewhere or Esc is pressed.
class SongContextMenu final
{
  public:
    static constexpr float Width = 200, RowHeight = 30, Padding = 4, RuleGap = 9;

    struct Item
    {
        std::string_view textKey; // Also the row node's name; a literal.
        bool ruleBefore{};        // Draws a rule above, except at the top.
    };

    void Initialize(PhantomCore::Visual2DCanvas &canvas, const TextCatalog &texts);
    void Shutdown() noexcept;
    // at is a Canvas point; the plate is kept inside the Canvas.
    void Open(PhantomCore::Point at, const std::vector<Item> &items);
    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept { return plate_ != nullptr && plate_->IsVisible(); }
    [[nodiscard]] bool Contains(PhantomCore::NodeId node) const noexcept;
    // The chosen item's place in the opened list; choosing closes the menu.
    [[nodiscard]] std::optional<std::size_t> ProcessAction(const PhantomCore::Action &action);
    void RefreshTexts();

  private:
    // Borrowed at Initialize from MusicSelectView, which keeps the Canvas (owner of these nodes) and the texts
    // until it calls Shutdown.
    PhantomCore::Visual2DCanvas *canvas_{};
    const TextCatalog *texts_{};
    PhantomCore::Visual2DNode *plate_{};
    std::vector<std::pair<PhantomCore::Visual2DNode *, std::string_view>> rows_; // Each row and its text key.
};

#pragma once
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include "Texts/TextCatalog.h"
#include <optional>
#include <string_view>
#include <vector>

// The right-click menu of a song card or difficulty row: the engine's popup menu at the pointer (UiTheme's
// ContextMenu look), one row per item. It stays above the song list until an item is chosen, a press lands
// elsewhere or Esc is pressed. The items and what each does are the song select's.
class SongContextMenu final
{
  public:
    struct Item
    {
        std::string_view textKey; // A literal.
        bool ruleBefore{};        // Starts a group: a rule above it, except at the top.
    };

    // canvas and texts: borrowed from MusicSelectView, which keeps them until it calls Shutdown. The menu keeps a copy
    // of the theme's ContextMenu look.
    void Initialize(PhantomCore::Visual2DCanvas &canvas, const TextCatalog &texts, const UiTheme &theme);
    void Shutdown() noexcept;
    // at is a Canvas point; the menu stays inside the Canvas. A menu already open closes first.
    void Open(PhantomCore::Point at, const std::vector<Item> &items);
    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept;
    // Whether node is the open menu or inside it.
    [[nodiscard]] bool Contains(std::optional<PhantomCore::NodeId> node) const noexcept;
    // The chosen item's place in the opened list; the menu has closed itself. Empty for every other action.
    [[nodiscard]] std::optional<std::size_t> ProcessAction(const PhantomCore::Action &action) const noexcept;

  private:
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    PhantomCore::PopupMenuStyle look_{};
    // The menu's owner: an empty node of its own under the Canvas root, so the menu's actions name this menu.
    std::optional<PhantomCore::NodeId> anchor_;
    std::optional<PhantomCore::OverlayId> overlay_;
};

#pragma once
#include "SongSearchBar.h"
#include "SongSelectionState.h"
#include "SongSelectUi.h"
#include <optional>
#include <string>
#include <vector>

// The right column's controls above the song list: the Songs folder, the search bar, the sort selector and the filter
// button, and the window the list scrolls in. It reports what was chosen; the song select changes the list.
// The Canvas owns the nodes.
class SongBrowserPanel final
{
  public:
    using SortMode = SongSelectionState::SortMode;

    SongBrowserPanel(PhantomCore::Visual2DNode &board, const SongSelectUi &ui, SortMode sort,
                     const std::wstring &searchText);
    // bounds: the column in the board's coordinates.
    void SetBounds(PhantomCore::Rect bounds);
    void RefreshTexts();
    // An active filter fills the button with cobalt so it reads as "on".
    void ShowFilterActive(bool active);
    // The folder drop-down's items and which one is shown.
    void ShowSongFolders(std::vector<std::wstring> names, std::size_t shown);
    // The chosen item's place among them.
    [[nodiscard]] std::optional<std::size_t> ChosenSongFolder(const PhantomCore::Action &action) const;
    [[nodiscard]] std::optional<SortMode> ChosenSort(const PhantomCore::Action &action) const;
    [[nodiscard]] bool IsFilterClick(const PhantomCore::Action &action) const noexcept;
    [[nodiscard]] SongSearchBar &Search() noexcept { return search_; }
    [[nodiscard]] PhantomCore::Visual2DNode &Node() noexcept { return *panel_; }
    [[nodiscard]] PhantomCore::Visual2DNode &Viewport() noexcept { return *viewport_; }

  private:
    const SongSelectUi ui_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> panel_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> folderSelector_;
    SongSearchBar search_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> sortSelector_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> filterButton_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> viewport_;
};

#include "SongBrowserPanel.h"
#include "Presentation/UiKit.h"
#include "SongSelectLayout.h"
#include "Texts/GameScene/MusicSelectScene/MusicSelectTexts.h"
#include <algorithm>
#include <utility>
#include <vector>

using namespace PhantomCore;

using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;
    using SortMode = SongBrowserPanel::SortMode;

    constexpr Rect ViewportArea{0.0F, layout::ViewportTop, layout::ListWidth, layout::BodyHeight - layout::ViewportTop};

    Visual2DNode &CreateColumn(Visual2DNode &board)
    {
        auto &panel = board.CreateChild("SongBrowser");
        panel.SetBounds(TopLeft(CalculateFrame(layout::CanvasSize.width).list, layout::CanvasSize.height));
        return panel;
    }

    std::vector<std::wstring> SortNames(const TextCatalog &texts)
    {
        std::vector<std::wstring> names;
        for (const auto name : MusicSelect(texts).sortModes)
            names.emplace_back(name);
        return names;
    }

    // The Songs folder and the sort look alike.
    Visual2DNode &CreateSelector(Visual2DNode &panel, const SongSelectUi &ui, const Rect area,
                                 std::vector<std::wstring> items, std::string name)
    {
        auto &selector = ui_kit::Dropdown(ui.theme->CompactDropdown(), panel, TopLeft(area, panel.NodeSize().height),
                                          std::move(items), std::move(name));
        selector.SetZIndex(10);
        ApplySkinPart(selector, *ui.visuals, *ui.skin, "SortSelector", {1.0F, 1.0F, 1.0F, 0.74F});
        return selector;
    }

    Visual2DNode &CreateSortSelector(Visual2DNode &panel, const SongSelectUi &ui, const SortMode sort)
    {
        auto &selector = CreateSelector(panel, ui, layout::SortSelector, SortNames(*ui.texts), "SortSelector");
        auto &behavior = ui_kit::DropdownOf(selector);
        behavior.SetSelectedIndex(static_cast<std::size_t>(sort));
        return selector;
    }

    Visual2DNode &CreateFilterButton(Visual2DNode &panel, const SongSelectUi &ui)
    {
        auto &button = CreateButton(panel, TopLeft(layout::FilterButton, panel.NodeSize().height), L"", "FilterButton");
        SetCornerRadius(button, 2.0F);
        StyleText(ui.theme->Fonts(), RequireComponent<TextVisualComponent>(button), 13.0F, 800, theme::BrandText,
                  TextAlignment::Center);
        return button;
    }

    // The song list's scroll view; a wheel unit moves one song.
    Visual2DNode &CreateViewport(Visual2DNode &panel)
    {
        return ui_kit::ScrollView(panel, TopLeft(ViewportArea, panel.NodeSize().height), ScrollAxis::Vertical,
                                  layout::ScrollStep, "SongViewport");
    }
} // namespace

SongBrowserPanel::SongBrowserPanel(Visual2DNode &board, const SongSelectUi &ui, const SortMode sort,
                                   const std::wstring &searchText)
    : ui_(ui), panel_(CreateColumn(board)),
      folderSelector_(CreateSelector(*panel_, ui, layout::SongFolderSelector, {}, "SongFolderSelector")),
      search_(*panel_, ui, searchText),
      sortSelector_(CreateSortSelector(*panel_, ui, sort)), filterButton_(CreateFilterButton(*panel_, ui)),
      viewport_(CreateViewport(*panel_))
{
}

void SongBrowserPanel::SetBounds(const Rect bounds)
{
    panel_->SetBounds(bounds);
    viewport_->SetBounds(TopLeft(ViewportArea, panel_->NodeSize().height));
}

void SongBrowserPanel::RefreshTexts()
{
    SetCaption(ui_.theme->Fonts(), *filterButton_, std::wstring(ui_.texts->Get("SongFilter.button")));
    auto &sort = ui_kit::DropdownOf(*sortSelector_);
    const std::size_t selected = sort.SelectedIndex();
    sort.SetItems(SortNames(*ui_.texts));
    sort.SetSelectedIndex(selected);
}

void SongBrowserPanel::ShowFilterActive(const bool active)
{
    VisualStyle style{};
    style.normal = active ? theme::Brand : Color{1.0F, 1.0F, 1.0F, 0.72F};
    style.hovered = active ? theme::BrandDeep : PureWhite;
    style.pressed = theme::BrandDeep;
    style.disabled = style.normal;
    RequireComponent<SpriteVisualComponent>(*filterButton_).SetStyle(style);
    RequireComponent<TextVisualComponent>(*filterButton_).SetTextColor(active ? PureWhite : theme::BrandText);
}

void SongBrowserPanel::ShowSongFolders(std::vector<std::wstring> names, const std::size_t shown)
{
    auto &folders = ui_kit::DropdownOf(*folderSelector_);
    // New items close an open list, so the same ones are left alone.
    if (folders.Items() != names)
        folders.SetItems(std::move(names));
    folders.SetSelectedIndex(shown);
}

std::optional<std::size_t> SongBrowserPanel::ChosenSongFolder(const Action &action) const
{
    return action.source == folderSelector_->Id() ? action.SelectedIndex() : std::nullopt;
}

std::optional<SongBrowserPanel::SortMode> SongBrowserPanel::ChosenSort(const Action &action) const
{
    const auto selected = action.SelectedIndex();
    if (!selected || action.source != sortSelector_->Id())
        return std::nullopt;
    return static_cast<SortMode>(std::min<std::size_t>(*selected, static_cast<std::size_t>(SortMode::BaseBpm)));
}

bool SongBrowserPanel::IsFilterClick(const Action &action) const noexcept
{
    return action.Type() == ActionType::Clicked && action.source == filterButton_->Id();
}

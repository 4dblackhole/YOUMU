#include "SongFavoriteTabs.h"
#include "Presentation/SkinVisualComponent.h"
#include "SongSelectLayout.h"
#include "Presentation/UiKit.h"
#include <algorithm>

using namespace PhantomCore;

using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;
    constexpr float TabHeight = 34.0F, TabGap = 16.0F, TabPadding = 2.0F, ManageWidth = 32.0F;
    // About one short tab per wheel unit; the bar sits in the gap under the tabs.
    constexpr float WheelStep = 48.0F, ScrollbarTop = -10.0F;

    [[nodiscard]] float TabWidth(const std::wstring_view name) noexcept
    {
        return std::clamp(EstimateCaptionWidth(name, 13.0F) + TabPadding * 2.0F, 22.0F, 160.0F);
    }
}

void SongFavoriteTabs::Initialize(Visual2DNode &parent, ScreenVisual2DManager &visuals, const TextCatalog &texts)
{
    texts_ = texts;
    visuals_ = visuals;
    root_ = parent.CreateChild("Favorites.Tabs");
    viewport_ = ui_kit::ScrollView(*root_, {}, ScrollAxis::Horizontal, WheelStep, "Favorites.TabViewport");
    content_ = View().Content();
    content_->SetName("Favorites.TabContent");
    scrollbar_ = ui_kit::Scrollbar(*theme_, *viewport_, {}, "Favorites.TabScroll");
    // The star opens folder management; it is an icon, not a caption. It stands beside the tabs inside their view
    // (outside the clipped content), so the wheel over it scrolls the tabs too.
    manage_ = CreateButton(*viewport_, {}, L"", "Favorites.Manage");
    ApplySpriteStyle(*manage_, {1.0F, 1.0F, 1.0F, 0.0F}, {1.0F, 1.0F, 1.0F, 0.72F});
    star_ = LeaseSkinImage(visuals, *skin_, Common(*skin_, L"Icons.star"));
    auto &star = CreateSprite(*manage_, {(ManageWidth - 18.0F) * 0.5F, (TabHeight - 18.0F) * 0.5F, 18.0F, 18.0F},
                              star_.Get(), "Icon");
    RequireComponent<SpriteVisualComponent>(star).SetTint(theme::BrandText);
}
void SongFavoriteTabs::Shutdown() noexcept
{
    root_.Reset();
    viewport_.Reset();
    content_.Reset();
    scrollbar_.Reset();
    manage_.Reset();
    texts_.Reset();
    visuals_.Reset();
    tabs_.clear();
    revision_.reset();
}
void SongFavoriteTabs::SetBounds(Rect bounds)
{
    if (!root_) return;
    root_->SetBounds(bounds);
    Layout();
    RevealSelected();
}
void SongFavoriteTabs::RevealSelected()
{
    const auto selected = std::ranges::find_if(tabs_, [this](const Tab &tab) { return tab.folder == selected_; });
    if (selected == tabs_.end()) return;
    static_cast<void>(View().ScrollToShow(selected->x, selected->x + selected->width));
}
ScrollViewComponent &SongFavoriteTabs::View() const
{
    return ui_kit::View(*viewport_);
}
void SongFavoriteTabs::AddTab(const std::optional<std::uint64_t> folder, std::wstring name, const bool selected, float &x)
{
    // Collection ids start at 1, so the All tab's node can be named 0.
    const std::string nodeName = "Favorites.Tab." + std::to_string(folder.value_or(0));
    const float width = TabWidth(name);
    auto &button = CreateButton(*content_, {x, 0, width, TabHeight}, std::move(name), nodeName);
    button.SetClipRect({0, 0, width, TabHeight});
    // Underline tabs: no tab surface, only the underline image on the chosen or hovered tab.
    VisualStyle style{};
    style.normal = style.hovered = style.pressed = style.disabled = {1.0F, 1.0F, 1.0F, 0.0F};
    const auto chosen = chosenUnderline_.Image(), hovered = hoveredUnderline_.Image();
    if (selected && chosen)
    {
        style.normalImage = style.hoveredImage = style.pressedImage = style.disabledImage = chosen;
        style.normal = style.hovered = style.pressed = style.disabled = PureWhite;
    }
    else if (hovered)
    {
        style.hoveredImage = style.pressedImage = hovered;
        style.hovered = style.pressed = PureWhite;
    }
    auto &sprite = RequireComponent<SpriteVisualComponent>(button);
    sprite.SetStyle(style);
    sprite.SetCornerRadius(0.0F);
    StyleText(theme_->Fonts(), RequireComponent<TextVisualComponent>(button), 13.0F, 800, selected ? theme::BrandText : theme::InkSoft,
              TextAlignment::Center);
    tabs_.push_back({button.Id(), folder, x, width});
    x += width + TabGap;
}
void SongFavoriteTabs::Refresh(const SongFavorites &favorites, const std::optional<std::uint64_t> selected)
{
    if (!root_) return;
    if (revision_ == favorites.Revision() && selected_ == selected && textRevision_ == texts_->Revision()) return;
    for (const auto &tab : tabs_) static_cast<void>(content_->RemoveChild(tab.node));
    tabs_.clear();
    chosenUnderline_.Refresh(*visuals_, *skin_, skin_->Image("MusicSelect", "Category.Selected"));
    hoveredUnderline_.Refresh(*visuals_, *skin_, skin_->Image("MusicSelect", "Category.Hovered"));
    float x{};
    AddTab(std::nullopt, std::wstring{texts_->Get("Favorites.all")}, !selected, x);
    for (const auto &folder : favorites.Values().folders)
        AddTab(folder.id, folder.name, selected == folder.id, x);
    extent_ = std::max(x - TabGap, 0.0F);
    const bool moved = selected_ != selected;
    selected_ = selected;
    revision_ = favorites.Revision();
    textRevision_ = texts_->Revision();
    Layout();
    if (moved) RevealSelected();
}
void SongFavoriteTabs::Layout()
{
    const float width = std::max(root_->NodeSize().width - ManageWidth - 4.0F, 1.0F);
    viewport_->SetBounds({0, 0, width, TabHeight});
    View().SetContentLength(extent_);
    manage_->SetBounds({width + 4.0F, 0, ManageWidth, TabHeight});
    // The horizontal bar lives in the gap under the tabs (outside the view) and appears only on overflow.
    scrollbar_->SetBounds({0, ScrollbarTop, width, theme_->Scrollbar(ScrollAxis::Horizontal).thickness});
}
std::optional<SongFavoriteTabs::Choice> SongFavoriteTabs::ProcessAction(const Action &action)
{
    if (action.Type() == ActionType::Clicked)
        for (const auto &tab : tabs_) if (action.source == tab.node) return Choice{tab.folder};
    return std::nullopt;
}
bool SongFavoriteTabs::IsManageAction(const Action &action) const noexcept
{
    return manage_ && action.Type() == ActionType::Clicked && action.source == manage_->Id();
}

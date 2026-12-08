#pragma once
#include "SongFavorites.h"
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiTheme.h"
#include "Texts/TextCatalog.h"
#include <optional>

class SongFavoriteTabs final
{
  public:
    // skin, theme: the game client's, which outlive every Scene and the views they own.
    SongFavoriteTabs(const SkinSetSelection &skin, const UiTheme &theme) noexcept : skin_(skin), theme_(theme) {}
    void Initialize(PhantomCore::Visual2DNode &parent, PhantomCore::ScreenVisual2DManager &visuals,
                    const TextCatalog &texts);
    void Shutdown() noexcept;
    void SetBounds(PhantomCore::Rect bounds);
    void Refresh(const SongFavorites &favorites, std::uint64_t selected);
    [[nodiscard]] std::optional<std::uint64_t> ProcessAction(const PhantomCore::Action &action);
    [[nodiscard]] bool IsManageAction(const PhantomCore::Action &action) const noexcept;
    [[nodiscard]] const PhantomCore::Visual2DNode *ManageButton() const noexcept { return manage_.Get(); }

  private:
    struct Tab
    {
        PhantomCore::NodeId node{};
        std::uint64_t folder{};
        float x{}, width{};
    };
    void Layout();
    void RevealSelected();
    [[nodiscard]] PhantomCore::ScrollViewComponent &View() const;
    void AddTab(std::uint64_t id, std::wstring name, bool selected, float &x);
    // The game client's; it outlives the tabs (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiTheme> theme_;         // The same.
    // Borrowed at Initialize from MusicSelectView, which keeps the Canvas (owner of these nodes), the texts and
    // the visuals until it calls Shutdown.
    PhantomCore::Borrowed<const TextCatalog> texts_;
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    // viewport_ is the tabs' horizontal scroll view (the one owner of their position); scrollbar_ is its bar.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> root_, viewport_, content_, scrollbar_, manage_;
    std::vector<Tab> tabs_;
    // The star's image (from Initialize) and the tabs' underlines (refreshed by Refresh after the old tabs are
    // removed). MusicSelectView declares the tabs before its Canvas handle, so Shutdown keeps them.
    PhantomCore::ImageLease star_;
    SkinImageCache chosenUnderline_, hoveredUnderline_;
    float extent_{};
    std::optional<std::uint64_t> revision_; // The collections' revision the tabs show; none before the first Refresh.
    std::uint64_t textRevision_{}, selected_{};
};

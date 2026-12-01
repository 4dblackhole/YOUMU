#pragma once
#include "SongFavorites.h"
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "Presentation/UiScrollbar.h"
#include "Texts/TextCatalog.h"
#include <optional>

class SongFavoriteTabs final
{
  public:
    // skin: the game client's selection, which outlives every Scene and the views they own.
    SongFavoriteTabs(const SkinSetSelection &skin, const UiFonts &fonts) noexcept : skin_(skin), fonts_(fonts) {}
    void Initialize(PhantomCore::Visual2DNode &parent, PhantomCore::ScreenVisual2DManager &visuals, TextCatalog &texts);
    void Shutdown() noexcept;
    void SetBounds(PhantomCore::Rect bounds);
    void Refresh(const SongFavorites &favorites, std::uint64_t selected);
    [[nodiscard]] std::optional<std::uint64_t> ProcessAction(const PhantomCore::Action &action);
    [[nodiscard]] bool IsManageAction(const PhantomCore::Action &action) const noexcept;
    bool Scroll(PhantomCore::Point position, float wheel);
    // Follows a drag of the tab scrollbar; call once per frame after the input router.
    void TrackScrollbar(std::optional<PhantomCore::Point> canvasPointer, bool leftButtonDown);
    [[nodiscard]] const PhantomCore::Visual2DNode *ManageButton() const noexcept { return manage_; }

  private:
    struct Tab
    {
        PhantomCore::NodeId node{};
        std::uint64_t folder{};
        float x{}, width{};
    };
    void Layout();
    void RevealSelected();
    void AddTab(std::uint64_t id, std::wstring name, bool selected, float &x);
    const SkinSetSelection &skin_; // The game client's; it outlives the tabs (see the constructor).
    const UiFonts &fonts_;         // The same.
    TextCatalog *texts_{};
    PhantomCore::ScreenVisual2DManager *visuals_{};
    PhantomCore::Visual2DNode *root_{}, *viewport_{}, *content_{}, *manage_{};
    UiScrollbar scrollbar_;
    std::vector<Tab> tabs_;
    float offset_{}, extent_{};
    std::uint64_t revision_{~std::uint64_t{}}, textRevision_{}, selected_{};
};

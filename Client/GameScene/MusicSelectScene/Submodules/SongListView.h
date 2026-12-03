#pragma once

#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiScrollbar.h"
#include "Presentation/UiTooltip.h"
#include "SongSelectionState.h"
#include "Texts/TextCatalog.h"

#include <cstddef>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

// Virtualized song list inside the browser's viewport. Every visible song has
// a row; only rows near the viewport have card nodes. The focused song's card
// expands with one button per visible difficulty. Selection itself stays in
// SongSelectionState; this view owns the rows, cards, scroll offset and bar. While the
// focused song is heard its title carries the now-playing mark, and a card line whose name is
// cut or that has several names hints them all.
class SongListView final
{
  public:
    struct SongClicked { std::size_t visiblePosition{}; };
    struct CreateDifficultyClicked { std::size_t visiblePosition{}; };
    struct PatternClicked { std::size_t pattern{}; }; // Catalog pattern index.
    using Click = std::variant<SongClicked, CreateDifficultyClicked, PatternClicked>;
    // What a right-click lands on: a song card (or its +) or one of the focused card's difficulties.
    struct ContextTarget
    {
        std::size_t visiblePosition{};
        std::optional<std::size_t> pattern; // Catalog pattern index on a difficulty row.
    };

    // skin, fonts: the game client's, which outlive every Scene and the views they own.
    SongListView(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin, const UiFonts &fonts,
                 const SongSelectionState &selection, const TextCatalog &texts, bool addsDifficulties) noexcept
        : visuals_(visuals), skin_(skin), fonts_(fonts), selection_(selection), texts_(texts), addsDifficulties_(addsDifficulties)
    {
    }

    // The viewport is a clipped node created by the browser column.
    void Attach(PhantomCore::Visual2DCanvas &canvas, PhantomCore::Visual2DInputRouter &router,
                PhantomCore::Visual2DNode &viewport);
    [[nodiscard]] PhantomCore::Visual2DNode *Viewport() const noexcept { return viewport_; }
    // The screen's tooltip, for the card name hints.
    void SetTooltip(UiTooltip &tooltip) noexcept { tooltip_ = &tooltip; }
    // Call after the viewport was resized.
    void SetLayout();

    // Rebuilds rows from the visible songs and the current focus.
    void Rebuild();
    void EnsureFocusedVisible();
    void ResetScroll() noexcept { scrollOffset_ = 0.0F; }
    void ScrollBy(float pixels);
    // Follows a scrollbar drag; call once per frame after the input router.
    void TrackScrollbar(std::optional<PhantomCore::Point> canvasPointer, bool leftButtonDown);
    // Shows the now-playing mark before the focused song's title while its audio plays.
    void SetNowPlaying(bool playing);
    [[nodiscard]] bool IsNowPlayingShown() const noexcept;
    // Hints card titles and artists whose line is cut or that have several names. Measured text
    // widths arrive after a frame, so the screen calls this every frame.
    void RefreshNameHints();
    // Restyles difficulty buttons after the selected pattern changed.
    void RefreshPatternSelection();
    [[nodiscard]] std::optional<Click> ProcessAction(const PhantomCore::Action &action) const;
    // The song or difficulty under the pointer (the router's hovered node), if any.
    [[nodiscard]] std::optional<ContextTarget> ContextTargetAt(PhantomCore::NodeId hovered) const;
    void Shutdown() noexcept;

  private:
    struct SongCard
    {
        std::size_t catalogIndex{};
        float top{};
        float height{};
        PhantomCore::Visual2DNode *button{};
        PhantomCore::Visual2DNode *title{};
        PhantomCore::Visual2DNode *artist{};
        std::size_t visiblePosition{};
        PhantomCore::NodeId createDifficultyId{};
        PhantomCore::Visual2DNode *nowPlaying{};
        float textLeft{}, textWidth{};
        bool titleHinted{}, artistHinted{};
    };

    void UpdateVisibleCards();
    void CreateCard(const SongCard &row, bool focused);
    PhantomCore::NodeId CreateDifficultyButton(PhantomCore::Visual2DNode &card, std::size_t visiblePosition, bool focused);
    void ApplyScrollOffset();
    void ApplyNowPlaying(const SongCard &card) const;
    void HintName(PhantomCore::Visual2DNode &line, const std::vector<std::string> &names, std::string_view romanized,
                  bool &hinted);
    void ClearNameHints();
    void UpdateScrollbar();
    [[nodiscard]] float VisibleBottom() const noexcept;

    PhantomCore::ScreenVisual2DManager &visuals_;
    const SkinSetSelection &skin_; // The game client's; it outlives the view (see the constructor).
    const UiFonts &fonts_;         // The same.
    const SongSelectionState &selection_;
    const TextCatalog &texts_;
    const bool addsDifficulties_{};
    // Borrowed from MusicSelectView (Attach, SetTooltip), which owns the Canvas, its nodes, the router and the
    // tooltip and calls Shutdown before releasing them.
    PhantomCore::Visual2DCanvas *canvas_{};
    PhantomCore::Visual2DInputRouter *router_{};
    PhantomCore::Visual2DNode *viewport_{};
    PhantomCore::Visual2DNode *content_{};
    UiScrollbar scrollbar_;
    UiTooltip *tooltip_{};
    std::vector<SongCard> cards_;
    std::vector<SongCard> rows_;
    std::vector<std::pair<PhantomCore::NodeId, std::size_t>> difficultyButtonIds_;
    std::size_t firstVisibleRow_{}, lastVisibleRow_{};
    bool cardsDirty_{true};
    bool nowPlaying_{};
    float scrollOffset_{};
    float contentHeight_{};
};

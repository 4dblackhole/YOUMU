#pragma once

#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiTheme.h"
#include "Presentation/UiKit.h"
#include "SongSelectionState.h"
#include "Texts/TextCatalog.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

// Virtualized song list inside the browser's viewport. Every visible song has
// a row; only rows near the viewport have card nodes. The focused song's card
// expands with one button per visible difficulty. Selection itself stays in
// SongSelectionState; this view owns the rows, cards and bar, and keeps the cards to what the viewport's scroll
// view (the one owner of the position) shows. While the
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

    // skin, theme: the game client's, which outlive every Scene and the views they own.
    SongListView(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin, const UiTheme &theme,
                 const SongSelectionState &selection, const TextCatalog &texts, bool addsDifficulties) noexcept
        : visuals_(visuals), skin_(skin), theme_(theme), selection_(selection), texts_(texts), addsDifficulties_(addsDifficulties)
    {
    }

    // The viewport is the browser column's scroll view (ui_kit::ScrollView).
    void Attach(PhantomCore::Visual2DCanvas &canvas, PhantomCore::Visual2DInputRouter &router,
                PhantomCore::Visual2DNode &viewport);
    // The screen's tooltip, for the card name hints.
    void SetTooltip(PhantomCore::Tooltip &tooltip) noexcept
    {
        tooltip_ = PhantomCore::Borrowed<PhantomCore::Tooltip>(tooltip);
    }
    // Call after the viewport was resized.
    void SetLayout();

    // Rebuilds rows from the visible songs and the current focus.
    void Rebuild();
    // What stays in its place while the focused card is scrolled out of view.
    enum class Unfocused : std::uint8_t
    {
        Position, // The list's position: the songs changed their order.
        FirstCard, // The first card whose top is shown: songs came or went around it.
    };
    // Rebuild after the list changed by itself: the focused card stays where it is on the screen, or what `away` names
    // when that card is not shown. Another song that took the focus is scrolled to.
    void RebuildInPlace(Unfocused away);
    // Shows the numbers of the focused song's difficulties again, with their hints.
    void RefreshDifficulties();
    void EnsureFocusedVisible();
    void ResetScroll();
    // Makes the cards for what the view shows after the wheel or the bar moved it; call once per frame after the
    // input router.
    void FollowScroll();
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
        // A shown card's nodes under content_ (empty for a layout row); the card ends them before its nodes go.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> button;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> title;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> artist;
        std::size_t visiblePosition{};
        PhantomCore::NodeId createDifficultyId{};
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> nowPlaying;
        float textLeft{}, textWidth{};
        bool titleHinted{}, artistHinted{};
        // The focused card's difficulty buttons with their catalog pattern index.
        std::vector<std::pair<PhantomCore::NodeId, std::size_t>> difficulties;
        // A shown card's song by its YMM path (empty for a layout row), which finds it in the next catalog.
        std::filesystem::path song;
    };

    // A shown card RebuildInPlace keeps at its place: its song by YMM path and where its row began.
    struct KeptCard
    {
        std::filesystem::path song;
        float top{};
    };
    // Nothing when the list's position is kept instead.
    [[nodiscard]] std::optional<KeptCard> CardToKeep(Unfocused away) const;
    // The top of the song's row; nothing when it is not listed.
    [[nodiscard]] std::optional<float> RowTop(const std::filesystem::path &song) const;

    // Removes the cards that left the view and makes those that entered it; a new list or height makes all of them.
    void UpdateVisibleCards();
    // Removes the cards whose row lies outside [first, last).
    void RemoveCardsOutside(std::size_t first, std::size_t last);
    void RemoveAllCards();
    void CreateCard(const SongCard &row, bool focused);
    PhantomCore::NodeId CreateDifficultyButton(PhantomCore::Visual2DNode &card, std::size_t visiblePosition,
                                               bool focused);
    void ApplyNowPlaying(const SongCard &card) const;
    void HintName(PhantomCore::Visual2DNode &line, const std::vector<std::string> &names, std::string_view romanized,
                  bool &hinted);
    void ClearHints(SongCard &card);
    void UpdateScrollRange();
    [[nodiscard]] float VisibleBottom() const noexcept;
    // The viewport's scroll view; null before Attach and after Shutdown.
    [[nodiscard]] PhantomCore::ScrollViewComponent *View() const noexcept;
    [[nodiscard]] float ScrollOffset() const noexcept;

    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    // The game client's; it outlives the view (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiTheme> theme_;         // The same.
    const SongSelectionState &selection_; // style-allow(reference-member): ClientLogic: no engine dependency
    PhantomCore::Borrowed<const TextCatalog> texts_;
    const bool addsDifficulties_{};
    // Borrowed from MusicSelectView (Attach, SetTooltip), which owns the Canvas, its nodes, the router and the
    // tooltip and calls Shutdown before releasing them.
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    // The add-difficulty button's + image (only where difficulties are added), refreshed each time all cards are made
    // after the old cards are removed. MusicSelectView declares this view before its Canvas handle, so Shutdown keeps
    // it.
    SkinImageCache plusIcon_;
    PhantomCore::Borrowed<PhantomCore::Visual2DInputRouter> router_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> viewport_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> content_;
    std::optional<PhantomCore::NodeId> scrollbar_; // The viewport's bar, found again by id.
    PhantomCore::Borrowed<PhantomCore::Tooltip> tooltip_;
    std::vector<SongCard> cards_;
    std::vector<SongCard> rows_;
    std::filesystem::path focusedSong_; // The song the rows were made with the focus on, by its YMM path; empty for none.
    std::optional<PhantomCore::NodeId> emptyLine_; // The line an empty catalog shows.
    // The rows [first, last) that have cards.
    std::size_t firstVisibleRow_{}, lastVisibleRow_{};
    float cardsHeight_{}; // The content's height the cards were placed in (they count from its bottom).
    bool cardsDirty_{true};
    bool nowPlaying_{};
    // The view's revision the cards were made for.
    std::uint64_t followedRevision_{};
    float contentHeight_{};
};

#pragma once
#include "Catalog/SongCatalog.h"
#include "Model/Submodules/NotationText.h"
#include "SongSelectUi.h"
#include "SongSelectionState.h"
#include <array>
#include <cstddef>
#include <functional>

class SongBackgroundPreview;

// The middle column: the picked song's jacket and names, and its chart's level and figures. It only shows what
// it is given. The Canvas owns the nodes.
class SongInformationPanel final
{
  public:
    static constexpr std::size_t StatCount = 5;

    SongInformationPanel(PhantomCore::Visual2DNode &board, const SongSelectUi &ui, SongBackgroundPreview &artwork);
    // bounds: the column in the board's coordinates.
    void SetBounds(PhantomCore::Rect bounds);
    void RefreshTexts();
    // song and texts: the picked song and its texts (SongSelectionState::Texts), both null when none is picked;
    // pattern: its picked chart, or null when it has none.
    void Show(const SongCatalogEntry *song, const SongTexts *texts, const SongCatalogPattern *pattern,
              TextNotation notation);
    // Call every frame: a changed name is measured after it is drawn, and the column is laid out again to that width.
    void FitMeasuredText();

    // Shows the difficulty of the chart shown again, with its hint.
    void RefreshDifficulty(const SongCatalogPattern &pattern);

  private:
    using NodeRef = std::reference_wrapper<PhantomCore::Visual2DNode>;
    // The widths the icons and the chart block were placed for (song_select::CaptionWidth).
    struct CaptionWidths
    {
        float artist{}, title{}, creator{}, pattern{};
        [[nodiscard]] bool operator==(const CaptionWidths &) const noexcept = default;
    };
    struct Stat
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> caption;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> value;
    };
    [[nodiscard]] static std::array<Stat, StatCount> CreateStats(const UiFonts &fonts,
                                                                 PhantomCore::Visual2DNode &panel);
    [[nodiscard]] CaptionWidths MeasureCaptions() const noexcept;
    void Layout();
    void LayoutNames(float center, float textWidth, float panelHeight);
    void LayoutDifficulty(float center, float textWidth, float panelHeight);
    void LayoutStats(float center, float panelHeight);
    void ShowSong(const SongCatalogEntry &song, const SongTexts &texts);
    void ClearSong();
    void ShowPattern(const SongCatalogPattern &pattern, TextNotation notation);
    void ClearPattern();
    void ShowStats(const SongCatalogPattern &pattern);
    // The tooltip of a figure cell, on its caption and its value; empty content removes it.
    void SetStatHint(std::size_t stat, const PhantomCore::TooltipContent &hint);

    const SongSelectUi ui_;
    PhantomCore::Borrowed<SongBackgroundPreview> artwork_; // MusicSelectView's, which outlives its parts.
    // The artist's and the creator's icon images (see MusicSelectView::Parts).
    PhantomCore::ImageLease artistImage_, creatorImage_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> panel_;
    // A music note before the artist and a quill before the creator, in the light cobalt of the mock-up.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> artistLabel_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> artistIcon_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> songLabel_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> creatorLabel_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> creatorIcon_;
    // Cobalt parallelogram with the chart name and its difficulty value.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> difficultyBlock_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> patternLabel_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> levelBadge_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> levelValue_;
    // Table rules: top, bottom, between the rows, then between the cells of the upper row and of the lower one.
    std::array<NodeRef, 6> statRules_;
    std::array<Stat, StatCount> stats_;
    CaptionWidths laidOut_;
};

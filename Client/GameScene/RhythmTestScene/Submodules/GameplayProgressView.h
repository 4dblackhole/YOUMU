#pragma once

#include "Common/RhythmTypes.h"
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "Texts/TextCatalog.h"

#include <optional>

class PlaySession;

// Caches the last compiled note/tail time and owns only progress presentation.
// Canvas owns the nodes; Shutdown releases observers before Canvas destruction.
class GameplayProgressView final
{
  public:
    // fonts is read only here (the time labels' face).
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin, const UiFonts &fonts,
                    PhantomCore::Visual2DNode &parent, const PlaySession &session);
    [[nodiscard]] float Height() const noexcept
    {
        return height_;
    }
    void SetLayout(PhantomCore::Rect bounds);
    void Update(RhythmTime time);
    void SetVisible(bool visible);
    void Shutdown() noexcept;

  private:
    void CacheLastNoteTime(const PlaySession &session);
    void CreateTimeLabels(const UiFonts &fonts);
    void UpdateFillLayout();

    // The bar's images; Shutdown keeps them (see GameplayPresenter).
    struct Images
    {
        PhantomCore::ImageLease background, track, fill, marker;
    };
    Images images_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> root_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> track_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> fill_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> marker_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> currentLabel_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> totalLabel_;
    std::optional<RhythmTime> endTime_; // The last note's end; none without playable notes.
    std::optional<std::int64_t> displayedSeconds_; // None until the label first shows a time.
    float height_{};
    float trackHeight_{};
    PhantomCore::Size markerSize_{};
    float labelWidth_{};
    float fraction_{};
};

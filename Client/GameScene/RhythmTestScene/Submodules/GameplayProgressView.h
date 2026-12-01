#pragma once

#include "Common/RhythmTypes.h"
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Texts/TextCatalog.h"

#include <optional>

class PlaySession;

// Caches the last compiled note/tail time and owns only progress presentation.
// Canvas owns the nodes; Shutdown releases observers before Canvas destruction.
class GameplayProgressView final
{
  public:
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                    PhantomCore::Visual2DNode &parent, const PlaySession &session, const TextCatalog &texts);
    [[nodiscard]] float Height() const noexcept
    {
        return height_;
    }
    void SetLayout(PhantomCore::Rect bounds);
    void Update(RhythmTime time);
    void Shutdown() noexcept;

  private:
    void CacheLastNoteTime(const PlaySession &session);
    void CreateTimeLabels();
    void UpdateFillLayout();

    PhantomCore::Visual2DNode *root_{};
    PhantomCore::Visual2DNode *track_{};
    PhantomCore::Visual2DNode *fill_{};
    PhantomCore::Visual2DNode *marker_{};
    PhantomCore::Visual2DNode *currentLabel_{};
    PhantomCore::Visual2DNode *totalLabel_{};
    std::optional<RhythmTime> endTime_; // The last note's end; none without playable notes.
    std::optional<std::int64_t> displayedSeconds_; // None until the label first shows a time.
    float height_{};
    float trackHeight_{};
    PhantomCore::Size markerSize_{};
    float labelWidth_{};
    float fraction_{};
};

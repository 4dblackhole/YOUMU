#pragma once

#include "INoteLook.h"

// Roll and big roll: a tinted head with long-note parts and ticks, and a remaining-hit badge on the lane while
// the roll counts hits.
class RollNoteLook final : public INoteLook
{
  public:
    // head, parts: the normal or the big art.
    constexpr RollNoteLook(TintedHeadArt NoteArt::*head, LongPartArt NoteArt::*parts) noexcept
        : head_(head), parts_(parts)
    {
    }
    [[nodiscard]] const NoteSprite &Head(const NoteArt &art) const noexcept override;
    void CreateParts(NoteVisualLayers &layers, const NoteLookContext &context) const override;

  private:
    TintedHeadArt NoteArt::*head_; // Members of NoteArt, not pointers to objects.
    LongPartArt NoteArt::*parts_;  // The same.
};

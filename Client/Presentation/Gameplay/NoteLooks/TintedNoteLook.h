#pragma once

#include "INoteLook.h"

// Don, Kat, their big notes and Purple: a tinted circle head with its overlay, and nothing else.
class TintedNoteLook final : public INoteLook
{
  public:
    // head: the normal or the big circle.
    explicit constexpr TintedNoteLook(TintedHeadArt NoteArt::*head) noexcept : head_(head)
    {
    }
    [[nodiscard]] const NoteSprite &Head(const NoteArt &art) const noexcept override;
    void CreateParts(NoteVisualLayers &layers, const NoteLookContext &context) const override;
    void ShowHead(NoteVisualLayers &layers, const NoteArt &art, PhantomCore::Color ambientColor) const override;

  private:
    TintedHeadArt NoteArt::*head_; // A member of NoteArt, not a pointer to an object.
};

#pragma once

#include "INoteLook.h"

// Don and Kat buzz: a normal tinted head with long-note parts and diamond ticks, without a badge.
class BuzzNoteLook final : public INoteLook
{
  public:
    [[nodiscard]] const NoteSprite &Head(const NoteArt &art) const noexcept override;
    void CreateParts(NoteVisualLayers &layers, const NoteLookContext &context) const override;
};

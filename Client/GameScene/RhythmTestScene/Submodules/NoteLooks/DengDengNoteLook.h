#pragma once

#include "INoteLook.h"

// DengDeng: an upright head on the lane; while it is hit and while it fades after completing, a DengDeng at the
// screen centre turns at its full size.
class DengDengNoteLook final : public INoteLook, public IFocusNoteLook
{
  public:
    [[nodiscard]] const NoteSprite &Head(const NoteArt &art) const noexcept override;
    void CreateParts(NoteVisualLayers &layers, const NoteLookContext &context) const override;
    [[nodiscard]] const IFocusNoteLook *Focus() const noexcept override { return this; }
    [[nodiscard]] float HitScale(float completion) const noexcept override;
    [[nodiscard]] float FinishScale(float progress) const noexcept override;
    [[nodiscard]] float Turns(RhythmTime time) const noexcept override;
};

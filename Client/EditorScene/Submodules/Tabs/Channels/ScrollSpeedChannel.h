#pragma once
#include "EffectChannel.h"

// Scroll speed: Whole (ScrollSpeed) as a curve around ×1 and Separate (NoteSpeed) as markers.
class ScrollSpeedChannel final : public EffectChannel
{
  public:
    ScrollSpeedChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EffectChannel(view, state, texts, editor_layout::Channel::ScrollSpeed, L"sliders", "Editor.channelScrollSpeed")
    {
    }
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor) const override;
    void DrawLane(const ComposeLane &lane) override;
};

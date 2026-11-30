#pragma once
#include "EffectChannel.h"

// Zones: Syncopation, Highlight and bar lines, each an On/Off state on its own row of the head and lane.
class ZonesChannel final : public EffectChannel
{
  public:
    ZonesChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EffectChannel(view, state, texts, editor_layout::Channel::Zones, L"zones", "Editor.channelZones")
    {
    }
    // The head lists the three rows with their states instead of one value.
    [[nodiscard]] std::wstring HeadValue(MusicalPosition) const override { return {}; }
    void DrawHead(MusicalPosition cursor) override;
    void DrawLane(const ComposeLane &lane) override;
};

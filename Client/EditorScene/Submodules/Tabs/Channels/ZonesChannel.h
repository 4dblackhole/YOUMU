#pragma once
#include "EffectChannel.h"
#include <array>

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
    void DeclareHead(EditorForm &heads) override;
    void ShowHead(EditorForm &heads, MusicalPosition cursor) override;
    void DrawLane(const ComposeLane &lane) override;

  private:
    struct ZoneRow
    {
        EditorForm::Id name, state;
    };
    std::array<ZoneRow, 3> rows_{};
};

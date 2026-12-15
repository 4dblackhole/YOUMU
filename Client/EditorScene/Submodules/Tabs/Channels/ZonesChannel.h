#pragma once
#include "EffectChannel.h"
#include <array>

// Zones: Syncopation, Highlight and bar lines, each an On/Off state with its own row of the graph and square of the
// head.
class ZonesChannel final : public EffectChannel
{
  public:
    ZonesChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EffectChannel(view, state, texts, editor_layout::Channel::Zones, "Editor.channelZones")
    {
    }
    // The head shows a square per zone instead of a value.
    [[nodiscard]] std::wstring HeadValue(MusicalPosition) const override { return {}; }
    void DeclareHead(EditorForm &heads, PhantomCore::Rect row) override;
    void ShowHead(EditorForm &heads, MusicalPosition cursor) override;
    void DrawGraph(const ComposeGraph &graph) override;

  private:
    std::array<EditorForm::Id, 3> squares_{};
};

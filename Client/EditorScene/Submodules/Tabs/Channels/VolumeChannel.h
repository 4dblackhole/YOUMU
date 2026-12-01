#pragma once
#include "EffectChannel.h"

// Volume: bus volume curves, one per bus the chart uses (HitSound always). Its single kind lets the list
// name each row's bus instead.
class VolumeChannel final : public EffectChannel
{
  public:
    VolumeChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EffectChannel(view, state, texts, editor_layout::Channel::Volume, L"volume", "Editor.channelVolume")
    {
    }
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor) const override;
    void DrawLane(const ComposeLane &lane) override;

  private:
    [[nodiscard]] float KindColumnWidth() const noexcept override { return 120; }
    [[nodiscard]] std::string_view KindColumnKey() const noexcept override { return "Editor.target"; }
    [[nodiscard]] std::wstring KindCell(const EffectCommand &command) const override;
    [[nodiscard]] bool ChoosesBus() const noexcept override { return true; }
    void DrawBusRow(PhantomCore::Rect row) override;
};

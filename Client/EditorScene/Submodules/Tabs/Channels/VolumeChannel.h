#pragma once
#include "EffectChannel.h"

// Volume: bus volume curves, one per bus the chart uses (HitSound always). Its single kind lets the list
// name each row's bus instead.
class VolumeChannel final : public EffectChannel
{
  public:
    VolumeChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EffectChannel(view, state, texts, editor_layout::Channel::Volume, "Editor.channelVolume")
    {
    }
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor, std::size_t line) const override;
    void DrawGraph(const ComposeGraph &graph) override;

  private:
    [[nodiscard]] std::wstring KindCell(const EffectCommand &command) const override;
    [[nodiscard]] std::optional<EditorForm::Id> DeclareBus(EditorForm &form, PhantomCore::Rect body,
                                                           float y) const override;
    void ShowBus(EditorForm &form, EditorForm::Id bus) const override;

  private:
    // What the list and the form call a target; the file's own name but for the long one.
    [[nodiscard]] std::wstring TargetName(std::string_view target) const;
};

#pragma once
#include "EffectChannel.h"

// Hit sounds: the YME's hit sound changes per mode sound choice (IEditorMode::SoundChoices), listed after
// the automation commands.
class HitSoundsChannel final : public EffectChannel
{
  public:
    HitSoundsChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EffectChannel(view, state, texts, editor_layout::Channel::HitSounds, "Editor.channelHitSounds")
    {
    }
    // The current sound of each key: the latest change at or before the cursor.
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor, std::size_t line) const override;
    void DrawGraph(const ComposeGraph &graph) override;

  private:
    [[nodiscard]] std::vector<EditorEffectSelection> Kinds() const override;
    [[nodiscard]] bool Holds(const EditorEffectSelection &selection) const override;
    // The sound of the key there, by its index in the chart's table.
    [[nodiscard]] std::string StartValue(const EditorEffectSelection &kind, const std::string &bus,
                                         MusicalPosition position) const override;
    [[nodiscard]] bool Lists(std::size_t row) const override;
};

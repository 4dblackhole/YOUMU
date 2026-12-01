#pragma once
#include "EffectChannel.h"

// Hit sounds: the YME's hit sound changes per mode sound choice (IEditorMode::SoundChoices), listed after
// the automation commands.
class HitSoundsChannel final : public EffectChannel
{
  public:
    HitSoundsChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EffectChannel(view, state, texts, editor_layout::Channel::HitSounds, L"drum", "Editor.channelHitSounds")
    {
    }
    // The current sound of each key: the latest change at or before the cursor.
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor) const override;
    void DrawLane(const ComposeLane &lane) override;

  private:
    [[nodiscard]] std::vector<EditorEffectSelection> Kinds() const override;
    [[nodiscard]] bool Holds(const EditorEffectSelection &selection) const override;
    [[nodiscard]] bool Lists(std::size_t row) const override;
};

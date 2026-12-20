#pragma once
#include "EffectChannel.h"

// Audio FX: reverb send and the low/high-pass cutoffs in use, each on its own scale; the form picks the bus.
class AudioEffectsChannel final : public EffectChannel
{
  public:
    AudioEffectsChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EffectChannel(view, state, texts, editor_layout::Channel::AudioEffects, "Editor.channelAudioEffects")
    {
    }
    // Only effects away from their neutral value are listed.
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor, std::size_t line) const override;
    void DrawGraph(const ComposeGraph &graph) override;

  private:
    [[nodiscard]] std::optional<EditorForm::Id> DeclareBus(EditorForm &form, PhantomCore::Rect body,
                                                           float y) const override;
    void ShowBus(EditorForm &form, EditorForm::Id bus) const override;
};

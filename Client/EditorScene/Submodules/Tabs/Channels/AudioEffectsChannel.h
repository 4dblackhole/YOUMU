#pragma once
#include "EffectChannel.h"

// Audio FX: reverb send and the low/high-pass cutoffs in use, each on its own scale; the form picks the bus.
class AudioEffectsChannel final : public EffectChannel
{
  public:
    AudioEffectsChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EffectChannel(view, state, texts, editor_layout::Channel::AudioEffects, L"fx", "Editor.channelAudioEffects")
    {
    }
    // Only effects away from their neutral value are listed.
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor) const override;
    void DrawLane(const ComposeLane &lane) override;

  private:
    [[nodiscard]] bool ChoosesBus() const noexcept override { return true; }
    void DrawBusRow(PhantomCore::Rect row) override;
};

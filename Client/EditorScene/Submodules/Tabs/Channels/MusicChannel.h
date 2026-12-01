#pragma once
#include "ComposeChannel.h"

// Music: the pattern offset in the head, the music's waveform around the cursor, and the offset and
// metronome panel.
class MusicChannel final : public ComposeChannel
{
  public:
    MusicChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : ComposeChannel(view, state, texts, editor_layout::Channel::Music, L"volume", "Editor.channelMusic")
    {
    }
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor) const override;
    void DrawLane(const ComposeLane &lane) override;
    void DrawPanel(PhantomCore::Rect body) override;
};

#pragma once
#include "ComposeChannel.h"

// Timing: BPM and measure length at the cursor, the timing directives as chips, and the directive list with
// its form.
class TimingChannel final : public ComposeChannel
{
  public:
    TimingChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : ComposeChannel(view, state, texts, editor_layout::Channel::Timing, L"clock", "Editor.channelTiming")
    {
    }
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor) const override;
    void DrawLane(const ComposeLane &lane) override;
    void DrawPanel(PhantomCore::Rect body) override;
};

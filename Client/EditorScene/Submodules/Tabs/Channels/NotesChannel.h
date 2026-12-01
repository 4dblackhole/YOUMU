#pragma once
#include "ComposeChannel.h"

// Notes: the lane itself. The mode draws its notes (IEditorMode::DrawChart) and its note panel; the Compose
// tab draws the lane head with the note spacing controls.
class NotesChannel final : public ComposeChannel
{
  public:
    NotesChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : ComposeChannel(view, state, texts, editor_layout::Channel::Notes, L"music", "Editor.channelNotes")
    {
    }
    // The note count of the lane head.
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor) const override;
    // The mode draws the lane after the other channels' rows.
    void DrawLane(const ComposeLane &) override {}
    void DrawPanel(PhantomCore::Rect body) override;
};

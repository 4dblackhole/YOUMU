#pragma once
#include "ComposeChannel.h"

// Notes: the lane itself. The mode draws its notes (IEditorMode::DrawChart) and its note panel; this channel's head is
// the lane head, with the note spacing controls under its caption and count.
class NotesChannel final : public ComposeChannel
{
  public:
    NotesChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : ComposeChannel(view, state, texts, editor_layout::Channel::Notes, L"music", "Editor.channelNotes")
    {
    }
    // The note count of the lane head.
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor) const override;
    void DeclareHead(EditorForm &heads) override;
    void ShowHead(EditorForm &heads, MusicalPosition cursor) override;
    // The mode draws the lane after the other channels' rows.
    void DrawLane(const ComposeLane &) override {}
    void DrawPanel(PhantomCore::Rect body) override;
    // Steps the realtime spacing to the next listed level (−1 narrower, +1 wider); nothing past either end.
    static void StepSpacing(EditorWorkspace &state, int direction);

  private:
    struct LaneHead
    {
        EditorForm::Id column, mark, caption, value, spacingCaption, narrower, spacing, wider;
    };
    LaneHead lane_{};
};

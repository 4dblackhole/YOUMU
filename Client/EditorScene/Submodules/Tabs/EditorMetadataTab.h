#pragma once
#include "../EditorModeForm.h"
#include "../EditorRevisions.h"
#include "EditorFormTab.h"
#include <optional>

// Metadata: the mode draws what only reads into each build (IEditorMode::DrawMetadata) and lists its fields and
// buttons on this tab's form (IEditorMode::ShowMetadata), which shows them again only when the document, the layout or
// the language changed. A new difficulty opens here and keeps the other tabs locked until it is created.
class EditorMetadataTab final : public EditorFormTab
{
  public:
    EditorMetadataTab(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EditorFormTab(view, state, texts)
    {
    }
    [[nodiscard]] std::string_view CaptionKey() const noexcept override { return "Editor.tabs.2"; }
    void Initialize(PhantomCore::Visual2DNode &editorNode) override;
    void Shutdown() noexcept override;
    void Resize() override;
    void Build() override;

  private:
    // The mode's view of the form; it borrows the form, so it goes first at Shutdown.
    std::optional<EditorModeForm> modeForm_;
    EditorRevisionWatch watch_{EditorChange::Document, EditorChange::Layout};
};

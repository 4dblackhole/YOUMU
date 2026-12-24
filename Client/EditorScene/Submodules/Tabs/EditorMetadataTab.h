#pragma once
#include "../EditorModeForm.h"
#include "../EditorRevisions.h"
#include "EditorFormTab.h"
#include <optional>

// Metadata: the mode draws what only reads into each build (IEditorMode::DrawMetadata) and lists its fields and
// buttons on this tab's form (IEditorMode::ShowMetadata), which shows them again only when the document, the layout or
// the language changed. It leads the mode's drag of a picture there (IEditorMode::BeginMetadataDrag). A new difficulty
// opens here and keeps the other tabs locked until it is created.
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
    void Show(bool current) override;
    void Build() override;
    [[nodiscard]] bool CancelGesture() noexcept override;
    bool UpdatePointer(const PhantomCore::InputState &input, PhantomCore::Point point) override;
    void UpdatePointerAway(const PhantomCore::InputState &input) override;

  private:
    // One Update of the drag under way; point: the pointer, none while it is outside the window (the drag then stays
    // where it was last seen).
    void FollowDrag(const PhantomCore::InputState &input, std::optional<PhantomCore::Point> point);
    // The next build shows the dragged value, in the picture and in its fields.
    void ShowDrag() noexcept;

    // The mode's view of the form; it borrows the form, so it goes first at Shutdown.
    std::optional<EditorModeForm> modeForm_;
    EditorRevisionWatch watch_{EditorChange::Document, EditorChange::Layout};
    // The document a drag of the mode's began on, while the drag goes on.
    std::optional<EditorDocumentKey> drag_;
};

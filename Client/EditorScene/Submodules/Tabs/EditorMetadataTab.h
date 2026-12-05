#pragma once
#include "../EditorForm.h"
#include "../EditorModeForm.h"
#include "../EditorRevisions.h"
#include "EditorTabBase.h"
#include <optional>

// Metadata: the mode draws what only reads into each build (IEditorMode::DrawMetadata) and lists its fields and
// buttons on this tab's form (IEditorMode::ShowMetadata), which shows them again only when the document, the drafts,
// the layout or the language changed. A new difficulty opens here and keeps the other tabs locked until it is created.
class EditorMetadataTab final : public EditorTabBase
{
  public:
    EditorMetadataTab(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EditorTabBase(view, state, texts)
    {
    }
    [[nodiscard]] std::string_view CaptionKey() const noexcept override { return "Editor.tabs.2"; }
    void Initialize(PhantomCore::Visual2DNode &editorNode) override;
    void Shutdown() noexcept override;
    void Resize() override;
    void Show(bool current) override;
    void Build() override;
    void BuildFailed() noexcept override;
    [[nodiscard]] Answer Handle(const PhantomCore::Action &action, const EditorActionContext &context) override;
    [[nodiscard]] std::optional<std::string> UpdateFields(const EditorActionContext &context) override;
    [[nodiscard]] bool Editing() const override;
    [[nodiscard]] bool Contains(const PhantomCore::Visual2DNode &node) const noexcept override;
    // The form, for a test that reads and presses it.
    [[nodiscard]] EditorForm *Form() noexcept { return form_.has_value() ? &*form_ : nullptr; }

  private:
    // Over the frame, above the surface; owned by the Canvas from Initialize until Shutdown.
    PhantomCore::Visual2DNode *node_{};
    std::optional<EditorForm> form_;
    std::optional<EditorModeForm> modeForm_;
    EditorRevisionWatch watch_{EditorChange::Document, EditorChange::Forms, EditorChange::Layout};
};

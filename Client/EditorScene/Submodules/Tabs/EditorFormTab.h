#pragma once
#include "../EditorForm.h"
#include "EditorTabBase.h"
#include <cstdint>
#include <optional>
#include <string>

// A tab with its own engine controls: an EditorForm on a node over the frame, above the surface like the view's fields.
// It hands the form the actions of its nodes, the focus that left a field and the pointer over its controls, and shows
// the form only while the tab is the current one. When the theme's looks change (a skin change) the form is emptied
// and the tab declares it again in the new looks.
class EditorFormTab : public EditorTabBase
{
  public:
    void Shutdown() noexcept override;
    void Show(bool current) override;
    void BuildFailed() noexcept override;
    [[nodiscard]] Answer Handle(const PhantomCore::Action &action, const EditorActionContext &context) override;
    [[nodiscard]] std::optional<EditorMessage> UpdateFields(const EditorActionContext &context) override;
    [[nodiscard]] bool Editing() const override;
    [[nodiscard]] bool Contains(const PhantomCore::Visual2DNode &node) const noexcept override;
    // The form, for a test that reads and presses it; null outside Initialize..Shutdown.
    [[nodiscard]] EditorForm *Form() noexcept { return form_.has_value() ? &*form_ : nullptr; }

  protected:
    EditorFormTab(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EditorTabBase(view, state, texts)
    {
    }
    // Makes the form's node under editorNode (named name) and the form on it.
    void InitializeForm(PhantomCore::Visual2DNode &editorNode, std::string name);
    // The form's node from its top-left in frame coordinates.
    void PlaceForm(PhantomCore::Rect rect);
    [[nodiscard]] EditorForm &FormOf() noexcept { return *form_; }
    // The form's node (a tab hangs nodes of its own under it), between InitializeForm and Shutdown.
    [[nodiscard]] PhantomCore::Visual2DNode &FormNode() noexcept { return *formNode_; }
    // True once after the theme's looks changed: the form is empty and the tab declares it again.
    [[nodiscard]] bool Restyled();

  private:
    // Over the frame, above the surface; owned by the Canvas from InitializeForm until Shutdown.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> formNode_;
    std::optional<EditorForm> form_;
    // The theme revision the form was declared in.
    std::uint64_t themeRevision_{};
};

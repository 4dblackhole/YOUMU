#pragma once
#include "../EditorView.h"

// What every tab and its parts work with: the workspace, the texts and the shell's drawing on the editor
// surface. The forwards keep tab code in the same terms as the shell's (frame coordinates).
class EditorTabDrawing
{
  protected:
    EditorTabDrawing(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : view_(view), state_(state), texts_(texts), frame_(view.FrameLayout())
    {
    }

    void Box(PhantomCore::Rect r, PhantomCore::Color color, float radius = 0) { view_.Box(r, color, radius); }
    void Label(PhantomCore::Rect r, std::wstring text, EditorTextStyle style = {})
    {
        view_.Label(r, std::move(text), style);
    }
    void Text(PhantomCore::Rect r, std::wstring text, float size = 20, PhantomCore::Color color = editor_ui::Ink)
    {
        view_.Text(r, std::move(text), size, color);
    }
    void Icon(PhantomCore::Rect r, std::wstring_view name, PhantomCore::Color tint) { view_.Icon(r, name, tint); }
    void Image(PhantomCore::Rect r, const std::filesystem::path &path, PhantomCore::Color tint)
    {
        view_.Image(r, path, tint);
    }
    // Actions take the view's context when they run and capture no tab or channel (EditorActionContext).
    void Button(PhantomCore::Rect r, std::wstring text, EditorAction action, bool selected = false)
    {
        view_.Button(r, std::move(text), std::move(action), selected);
    }
    void Control(PhantomCore::Rect r, EditorAction action) { view_.Control(r, std::move(action)); }
    // A field of a panel's draft. edit(workspace, typed) writes it; the draft outlives the field's commit.
    template <class Edit> void DraftField(PhantomCore::Rect r, std::wstring_view label, const std::string &value, Edit edit)
    {
        InputField(r, std::wstring(label), editor_ui::Wide(value),
                   [edit](const EditorActionContext &context, const std::string &typed) -> std::optional<std::string> {
                       edit(context.state, typed);
                       context.state.RequestRebuild();
                       return std::nullopt;
                   },
                   true);
    }
    void InputField(PhantomCore::Rect r, std::wstring label, std::wstring text, EditorTextFields::Commit commit,
                    bool number = false, bool showLabel = true, EditorTextFields::Typing typing = {})
    {
        view_.InputField(r, std::move(label), std::move(text), std::move(commit), number, showLabel,
                         std::move(typing));
    }
    void DrawSwitch(PhantomCore::Rect row, std::wstring caption, bool on, EditorAction toggle)
    {
        view_.DrawSwitch(row, std::move(caption), on, std::move(toggle));
    }
    void PlaceNode(PhantomCore::Visual2DNode &target, PhantomCore::Rect r) const { view_.PlaceNode(target, r); }
    [[nodiscard]] float PixelScale() const noexcept { return view_.PixelScale(); }
    [[nodiscard]] EditorTextSet Texts() const noexcept { return view_.Texts(); }
    [[nodiscard]] EditorModeAreas Areas() const noexcept { return view_.Areas(); }
    [[nodiscard]] float ContentRight() const noexcept { return view_.ContentRight(); }
    [[nodiscard]] PhantomCore::Rect PanelBody() const noexcept { return view_.PanelBody(); }

    // The view owns every tab (EditorView::tabs_) and a tab owns its parts, so the view outlives them; the
    // view's own references to the workspace and texts outlive the view (EditorView).
    EditorView &view_;
    PhantomCore::Borrowed<EditorWorkspace> state_;
    PhantomCore::Borrowed<TextCatalog> texts_;
    // The view's current frame (a member of the view); it changes with the window size.
    const editor_layout::Frame &frame_;
};

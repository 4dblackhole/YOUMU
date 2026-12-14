#pragma once
#include "EditorForm.h"
#include "Modes/IEditorMode.h"
#include "Presentation/UiTheme.h"

// A mode's form (IEditorModeForm) over an EditorForm: the mode's callbacks become the form's commands, its looks the
// theme's. The mode's areas come from the drawing it is lent for builds (the editor view).
class EditorModeForm final : public IEditorModeForm
{
  public:
    // form, theme and areas outlive this adapter (the tab that owns all three keeps them together).
    EditorModeForm(EditorForm &form, const UiTheme &theme, const IEditorModeDrawing &areas) noexcept
        : form_(form), theme_(theme), areas_(areas)
    {
    }

    [[nodiscard]] EditorModeAreas Areas() const override { return areas_->Areas(); }
    [[nodiscard]] bool Holds(Id id) const override { return form_->Node(id) != nullptr; }
    Id Label(PhantomCore::Rect rect, std::wstring text, const EditorFormText &look) override;
    Id Field(PhantomCore::Rect rect, std::wstring caption, bool number, Commit commit) override;
    Id Value(PhantomCore::Rect rect, std::wstring caption, const std::wstring &text) override
    {
        return form_->Value(rect, std::move(caption), text);
    }
    Id Button(PhantomCore::Rect rect, std::wstring text, Click click) override;
    Id PanelButton(PhantomCore::Rect rect, std::wstring text, bool primary, Click click) override;
    Id Switch(PhantomCore::Rect row, std::wstring caption, std::function<void(bool on)> toggle) override;
    Id Choice(PhantomCore::Rect row, std::vector<std::wstring> options, std::function<void(std::size_t)> choose) override;
    void SetText(Id id, const std::wstring &text) override { form_->SetText(id, text); }
    void SetChosen(Id id, std::size_t index) override { form_->SetChosen(id, index); }
    void SetOn(Id id, bool on) override { form_->SetOn(id, on); }
    void SetLit(Id id, bool lit) override;
    void SetPlaceholder(Id id, const std::wstring &text) override { form_->SetPlaceholder(id, text); }
    void SetStep(Id id, Step step) override { form_->SetStep(id, std::move(step)); }
    [[nodiscard]] std::string Typed(Id id) const override;
    void OnTyped(Click typed) override;
    void OnSubmitted(Click submitted) override;
    void SetVisible(Id id, bool visible) override { form_->SetVisible(id, visible); }
    void SetEnabled(Id id, bool enabled) override { form_->SetEnabled(id, enabled); }
    void Place(Id id, PhantomCore::Rect rect) override { form_->Place(id, rect); }
    void Reset() override { form_->Reset(); }

  private:
    PhantomCore::Borrowed<EditorForm> form_;
    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::Borrowed<const IEditorModeDrawing> areas_;
};

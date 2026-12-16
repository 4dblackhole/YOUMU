#include "EditorModeForm.h"
#include "EditorSupport.h"
#include "Utf8/Utf8.h"
#include <utility>

using namespace PhantomCore;

namespace
{
    // A caption longer than its button shrinks to fit, down to the smallest size.
    constexpr float SmallestButtonText = 9, ButtonTextRoom = 10;
} // namespace

EditorFormId EditorModeForm::Label(const Rect rect, std::wstring text, const EditorFormText &look)
{
    const auto &label = theme_->Editor().formLabel;
    ControlTextStyle style{{}, look.size.value_or(label.size), look.weight.value_or(label.weight),
                           look.color.value_or(label.color)};
    if (look.number)
    {
        // Upright, as the Compose heads' values: the italic face sets % apart from its number.
        const auto face = theme_->Fonts().Number(style.weight, false);
        style.fonts = {face.font, {}};
        style.weight = face.weight;
    }
    return form_->Label(rect, std::move(text), style, look.alignment);
}

EditorFormId EditorModeForm::Field(const Rect rect, std::wstring caption, const bool number, Commit commit)
{
    return form_->Field(rect, std::move(caption), number,
                       [commit = std::move(commit)](const EditorActionContext &, const std::string &typed) {
                           return commit(typed);
                       });
}

EditorFormId EditorModeForm::Button(const Rect rect, std::wstring text, Click click)
{
    ButtonStyle look = theme_->SecondaryButton();
    while (look.text.size > SmallestButtonText && editor_ui::EstimateTextWidth(text, look.text.size) > rect.width - ButtonTextRoom)
        look.text.size -= 1;
    look.padding = 0;
    return form_->Button(rect, std::move(text), look, [click = std::move(click)](const EditorActionContext &) { click(); });
}

EditorFormId EditorModeForm::PanelButton(const Rect rect, std::wstring text, const bool primary, Click click)
{
    const auto &looks = theme_->Compose();
    return form_->Button(rect, std::move(text), primary ? looks.toggleOn : looks.toggle,
                         [click = std::move(click)](const EditorActionContext &) { click(); });
}

void EditorModeForm::SetLit(const Id id, const bool lit)
{
    const auto &looks = theme_->Compose();
    form_->SetLook(id, lit ? looks.toggleOn : looks.toggle);
}

std::string EditorModeForm::Typed(const Id id) const
{
    return utf8::ToUtf8Lossy(form_->Typed(id));
}

void EditorModeForm::OnTyped(Click typed)
{
    form_->OnTyped([typed = std::move(typed)](const EditorActionContext &) { typed(); });
}

void EditorModeForm::OnSubmitted(Click submitted)
{
    form_->OnSubmitted([submitted = std::move(submitted)](const EditorActionContext &) { submitted(); });
}

EditorFormId EditorModeForm::Switch(const Rect row, std::wstring caption, std::function<void(bool)> toggle)
{
    return form_->Switch(row, std::move(caption),
                        [toggle = std::move(toggle)](const EditorActionContext &, const bool on) { toggle(on); });
}

EditorFormId EditorModeForm::Choice(const Rect row, std::vector<std::wstring> options,
                                    std::function<void(std::size_t)> choose)
{
    return form_->Choice(row, std::move(options), theme_->Compose().segments,
                        [choose = std::move(choose)](const EditorActionContext &, const std::size_t index) { choose(index); });
}

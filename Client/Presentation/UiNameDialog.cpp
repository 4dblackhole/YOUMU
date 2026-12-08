#include "UiNameDialog.h"
#include <array>
#include <utility>

using namespace PhantomCore;
using namespace ui_modal;

namespace
{
    // A 440 wide modal; the body holds the caption over a 40 high field.
    constexpr float Width = 440, CaptionHeight = 20, FieldTop = 28, FieldHeight = 40;
    constexpr float BodyHeight = FieldTop + FieldHeight;
} // namespace

UiNameDialog::UiNameDialog(Visual2DCanvas &canvas, const SkinSetSelection &skin, const UiTheme &theme,
                           std::string prefix, ScreenVisual2DManager *visuals)
    : fonts_(theme.Fonts()), modal_(canvas, skin, theme, {prefix, Width, true, true,
                                                          Borrowed<ScreenVisual2DManager>(visuals), false})
{
    auto &body = modal_.Body();
    caption_ = CreateText(*fonts_, body, prefix + ".Caption", 13, 600, Ink);
    field_ = CreateField(theme, body, prefix + ".Field", false);
    Layout();
}

void UiNameDialog::Layout()
{
    modal_.Layout(BodyHeight);
    const float width = modal_.BodyWidth();
    Place(*caption_, {0, 0, width, CaptionHeight}, BodyHeight);
    PlaceField(*field_, {0, FieldTop, width, FieldHeight}, BodyHeight);
}

void UiNameDialog::Open(Request request)
{
    check_ = std::move(request.check);
    tooLong_ = std::move(request.tooLong);
    modal_.SetTexts(request.title, L"", request.cancel, request.ok);
    SetText(*fonts_, *caption_, request.caption);
    SetFieldText(*field_, request.name);
    // The field keeps at most its maximum length; a longer name shows cut, and saving the cut text would lose the rest.
    const std::wstring_view shown = FieldInput(*field_).Text();
    cut_.reset();
    if (shown.size() < request.name.size())
        cut_ = std::wstring(shown);
    modal_.SetStatus(cut_ ? std::wstring_view{tooLong_} : std::wstring_view{});
    Layout();
    modal_.SetVisible(true);
    StyleField(*field_, true);
    for (const auto &child : field_->Children())
        if (child->Name() == "Input")
            focusRequest_ = child->Id();
}

void UiNameDialog::Close() noexcept
{
    modal_.SetVisible(false);
    check_ = nullptr;
    focusRequest_.reset();
    cut_.reset();
}

std::optional<NodeId> UiNameDialog::TakeFocusRequest() noexcept
{
    return std::exchange(focusRequest_, std::nullopt);
}

UiNameDialog::Answer UiNameDialog::Submit()
{
    std::wstring name(FieldInput(*field_).Text());
    if (cut_ && name == *cut_)
    {
        modal_.SetStatus(tooLong_);
        Layout();
        return {true, std::nullopt};
    }
    if (check_)
    {
        if (auto problem = check_(name))
        {
            modal_.SetStatus(*problem);
            Layout();
            return {true, std::nullopt};
        }
    }
    Close();
    return {true, std::move(name)};
}

UiNameDialog::Answer UiNameDialog::ProcessAction(const Action &action)
{
    if (!IsOpen())
        return {};
    const std::array fields{field_};
    if (const auto request = FieldRequestOf(fields, action))
    {
        StyleField(*field_, true);
        if (*request == FieldRequest::Apply)
            return Submit();
        if (*request == FieldRequest::Close)
        {
            Close();
            return {true, std::nullopt};
        }
        // The field's focus and text reports only repaint it; the host has nothing to redo (a press that took the
        // focus off the field goes on to click the button it fell on).
        return {};
    }
    if (action.Type() != ActionType::Clicked || !modal_.Owns(action.source))
        return {};
    if (modal_.IsPrimary(action.source))
        return Submit();
    if (modal_.IsCancel(action.source) || modal_.IsClose(action.source))
        Close();
    return {true, std::nullopt};
}

UiNameDialog::Answer UiNameDialog::ProcessInput(const InputState &input, const KeyboardResult &keys)
{
    if (!IsOpen())
        return {};
    const auto click = modal_.KeyClick(input, keys);
    return click ? ProcessAction(*click) : Answer{};
}

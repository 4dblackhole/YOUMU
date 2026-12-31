#include "SkinMixDialog.h"
#include "OptionsPanelStyle.h"

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    constexpr float Width = 980, BodyHeight = 462, TreeWidth = 404, ColumnGap = 20;
} // namespace

SkinMixDialog::SkinMixDialog(OptionsContext &context)
    : context_(context), model_(context),
      modal_(context.Canvas(), context.Skin(), context.Theme(),
             {"Options.SkinMix", Width, true, false, Borrowed<ScreenVisual2DManager>(context.Visuals()), true}),
      tree_(context, model_, modal_.Body()), choices_(context, model_, modal_.Body())
{
}

const Visual2DNode *SkinMixDialog::Panel() const noexcept
{
    return IsOpen() ? modal_.Body().Parent() : nullptr;
}

void SkinMixDialog::Open()
{
    model_.ReadSkins();
    modal_.SetStatus({});
    RefreshTexts();
    Layout();
    modal_.SetVisible(true);
    ChoosePlace(model_.ChosenPlace());
}

void SkinMixDialog::Close() noexcept
{
    modal_.SetVisible(false);
    choices_.Clear();
}

void SkinMixDialog::RefreshTexts()
{
    const auto &texts = context_->Texts();
    modal_.SetTexts(texts.Get("Options.skinMix"), texts.Get("Options.skinMixReset"), L"", texts.Get("Options.skinMixDone"));
    if (!IsOpen())
        return;
    tree_.ShowAgain();
    choices_.ShowAgain();
}

void SkinMixDialog::Layout()
{
    modal_.Layout(BodyHeight);
    constexpr float RightLeft = TreeWidth + ColumnGap;
    tree_.SetBounds({0, 0, TreeWidth, BodyHeight});
    choices_.SetBounds({RightLeft, 0, modal_.BodyWidth() - RightLeft, BodyHeight});
}

void SkinMixDialog::FollowRows()
{
    tree_.Follow();
    choices_.Follow();
}

void SkinMixDialog::Update(const double elapsedSeconds)
{
    if (!IsOpen())
        return;
    FollowRows();
    choices_.Update(elapsedSeconds, context_->Canvas().PixelScale() * modal_.Scale());
}

void SkinMixDialog::ChoosePlace(const std::size_t place)
{
    model_.ChoosePlace(place);
    tree_.ShowAgain();
    choices_.ShowPlace();
    FollowRows();
    context_->InvalidateHitTest();
}

void SkinMixDialog::Choose(const SkinChoiceChange &choice)
{
    if (choice.skin != context_->Skin().ChosenFor(choice.place))
        Save({&choice, 1});
}

void SkinMixDialog::Reset()
{
    const auto changes = model_.ResetChoices();
    if (!changes.empty())
        Save(changes);
}

void SkinMixDialog::Save(const std::span<const SkinChoiceChange> changes)
{
    const auto failed = context_->Skin().Choose(changes);
    modal_.SetStatus(failed ? WideText(*failed) : std::wstring{});
    if (!failed)
        context_->SkinChanged();
    context_->RefreshTexts();
    Layout();
    FollowRows();
    context_->InvalidateHitTest();
}

bool SkinMixDialog::ProcessClick(const NodeId source)
{
    if (const auto place = tree_.PlaceAt(source))
    {
        ChoosePlace(*place);
        return true;
    }
    if (!tree_.ToggleFold(source))
        return choices_.PlaySounds(source);
    FollowRows();
    context_->InvalidateHitTest();
    return true;
}

bool SkinMixDialog::ProcessAction(const Action &action)
{
    const bool clicked = action.Type() == ActionType::Clicked;
    const bool elsewhere = clicked && !modal_.Owns(action.source);
    if (!IsOpen() || elsewhere)
        return false;
    if (const auto choice = choices_.ChoiceOf(action))
    {
        Choose(*choice);
        return true;
    }
    if (!clicked)
        return false;
    if (modal_.IsPrimary(action.source) || modal_.IsClose(action.source))
        Close();
    else if (modal_.IsReset(action.source))
        Reset();
    else
        return ProcessClick(action.source);
    context_->InvalidateHitTest();
    return true;
}

void SkinMixDialog::ProcessInput(const InputState &input, const KeyboardResult &keys)
{
    if (!IsOpen())
        return;
    if (const auto click = modal_.KeyClick(input, keys))
        static_cast<void>(ProcessAction(*click));
}

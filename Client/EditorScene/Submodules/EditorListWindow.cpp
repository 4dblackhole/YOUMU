#include "EditorView.h"
#include "Presentation/SceneWheel.h"
#include <utility>

using namespace PhantomCore;
using namespace editor_ui;

void EditorView::OpenList(EditorListRequest request)
{
    // A drag or typing in progress ends; the editor behind the window takes no input.
    EndEditing();
    ClosePopups();
    pointer_.Reset(*canvas.Get());
    applyList_ = std::move(request.apply);
    list_->Open(request.list, {texts_->Get("Editor.add"), texts_->Get("Editor.cancel"), texts_->Get("Editor.applyRow")});
}

void EditorView::TakeListAnswer(UiListDialog::Answer answer)
{
    if (!answer.rows)
        return;
    if (const auto refused = applyList_(std::move(*answer.rows)))
        list_->Refuse(Wide(refused->message));
    else
        list_->Close();
}

void EditorView::UpdateList(const InputState &input)
{
    const KeyboardResult keys = RouteInput(input, SceneWheelDelta(input));
    for (const auto &action : canvas.Get()->TakeActions())
        TakeListAnswer(list_->ProcessAction(action));
    TakeListAnswer(list_->ProcessInput(input, keys));
    if (const auto field = list_->TakeFocusRequest())
        static_cast<void>(keyboard_.Focus(*canvas.Get(), *field, textInput_.Get()));
    if (list_->IsOpen())
        return;
    // Closed by Apply, Cancel, a key or the overlay layer: the editor below starts from no press and no focus.
    applyList_ = nullptr;
    keyboard_.Blur();
    pointer_.Reset(*canvas.Get());
    state_->RequestRebuild();
}

#include "EditorPatternCreation.h"
#include "Presentation/SceneWheel.h"
#include "EditorView.h"
using namespace PhantomCore;

using namespace editor_ui;

namespace
{
    // Buttons of the unsaved-changes alert, left to right.
    enum LeaveButton : std::size_t
    {
        Discard,
        Cancel,
        Save
    };
} // namespace

void EditorView::ShowAlert(AlertContent content, AlertPurpose purpose)
{
    // A drag or typing in progress ends; the editor behind the alert takes no input.
    EndEditing();
    shell_.Menus().Close();
    pointer_.Reset(*canvas.Get());
    alertPurpose_ = purpose;
    alert_->Show(std::move(content));
    state_->RequestRebuild();
}

void EditorView::ShowFailure(AlertKind kind, std::string_view titleKey, std::string_view messageKey, std::string detail)
{
    ShowAlert({kind, std::wstring(texts_->Get(titleKey)), std::wstring(texts_->Get(messageKey)), Wide(detail),
               {{std::wstring(texts_->Get("Alert.close")), true, false, true}}},
              AlertPurpose::Notice);
}

void EditorView::ConfirmLeave()
{
    // Discard stands apart at the left; Esc cancels and Enter saves.
    ShowAlert({AlertKind::Warning, std::wstring(texts_->Get("Editor.unsavedTitle")), std::wstring(Texts().discardChanges),
               {},
               {{std::wstring(texts_->Get("Editor.discard")), false, true},
                {std::wstring(texts_->Get("Editor.cancel")), false, false, true},
                {std::wstring(Texts().save), true}}},
              AlertPurpose::Leave);
}

bool EditorView::UpdateAlert(const InputState &input)
{
    auto &target = *canvas.Get();
    // The alert's detail scrolls with the wheel.
    pointer_.Process(target, PointerOf(input, SceneWheelDelta(input)));
    alert_->ProcessActions(target.TakeActions());
    const auto purpose = alertPurpose_;
    const auto chosen = alert_->Update(input);
    if (alert_->IsOpen())
        return false;
    pointer_.Reset(target);
    state_->RequestRebuild();
    if (!chosen || purpose != AlertPurpose::Leave)
        return false;
    if (*chosen == Discard)
        return true;
    // A failed save opens its own alert and the editor stays.
    return *chosen == Save && SaveDocument();
}

bool EditorView::SaveDocument()
{
    const bool creating = state_->Creating();
    // A refused or failed write names the document it was writing.
    const auto showStopped = [this, creating](const std::string &reason)
    {
        const auto path = state_->Document().SourcePath();
        const std::string detail = path.empty() ? std::string{} : Utf8(path.wstring()) + "\n";
        ShowFailure(AlertKind::Error, creating ? "Editor.createFailedTitle" : "Editor.saveFailedTitle",
                    creating ? "MusicSelect.createDifficultyError" : "Editor.saveFailedMessage", detail + reason);
    };
    std::optional<EditorWorkspace::SaveRefusal> refused;
    try
    {
        refused = state_->Save();
    }
    catch (const std::exception &error) // style-allow(catch): ChartEditor::Save reports a failed write by throwing.
    {
        // An I/O failure stops the save like the document's refusal does.
        showStopped(error.what());
        return false;
    }
    if (!refused)
        return true;
    const auto *failure = std::get_if<CreationFailure>(&*refused);
    if (!failure)
    {
        showStopped(std::get<EditError>(*refused).message);
        return false;
    }
    if (failure->reason == Failure::WriteFailed)
    {
        showStopped(failure->detail);
        return false;
    }
    // A name or folder the user can change is a field problem, not a stopped operation.
    if (failure->reason == Failure::InvalidMetadata)
    {
        ShowFailure(AlertKind::Error, "Editor.createFailedTitle", "MusicSelect.createDifficultyError", failure->detail);
        return false;
    }
    const auto key = failure->reason == Failure::ExistingFolder ? "MusicSelect.createDifficultyExists"
                                                                : "MusicSelect.createDifficultyNameError";
    state_->SetStatus(Utf8(std::wstring(texts_->Get(key))) + " (" + failure->detail + ")");
    return false;
}

void EditorView::Paste(bool includeBlanks)
{
    // The copied block is all-or-nothing, so a refusal or a failure changed nothing.
    std::optional<EditorWorkspace::BlockRefusal> refused;
    try
    {
        refused = state_->PasteSelection(includeBlanks);
    }
    catch (const std::exception &error) // style-allow(catch): YOUMU.Chart throws on a pasted block it cannot compile.
    {
        refused = EditError{error.what()};
    }
    if (refused)
        ShowFailure(AlertKind::Warning, "Editor.pasteFailedTitle", "Editor.pasteFailedMessage", RefusalText(*refused));
}

std::string EditorView::RefusalText(const EditorWorkspace::BlockRefusal &refused) const
{
    if (const auto *error = std::get_if<EditError>(&refused))
        return error->message;
    const auto &position = std::get<EditorWorkspace::RefusedNote>(refused).position;
    return Utf8(texts_->Format("Editor.noteAtLongEndFormat", position.measure + 1, Wide(Fraction(position.fraction))));
}

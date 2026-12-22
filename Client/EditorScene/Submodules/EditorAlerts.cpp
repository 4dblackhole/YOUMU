#include "EditorPatternCreation.h"
#include "Presentation/SceneWheel.h"
#include "EditorView.h"
#include "Utf8/Utf8.h"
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
    // Buttons of the alert before a save that deletes records, left to right.
    enum DeleteRecordsButton : std::size_t
    {
        KeepRecords,
        SaveAndDelete
    };
    // Buttons of the alert before Reload drops unsaved edits, left to right.
    enum ReloadButton : std::size_t
    {
        DiscardAndReload,
        KeepEdits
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

void EditorView::ShowFailure(AlertKind kind, std::string_view titleKey, std::string_view messageKey,
                             std::wstring detail)
{
    ShowAlert({kind,
               std::wstring(texts_->Get(titleKey)),
               std::wstring(texts_->Get(messageKey)),
               std::move(detail),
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

void EditorView::Reload()
{
    // A new difficulty has no files to read again; it only looks for its BG and YMM.
    if (!state_->Document().Dirty() || state_->Creating())
    {
        ReloadNow();
        return;
    }
    // Esc keeps the edits.
    ShowAlert({AlertKind::Warning, std::wstring(texts_->Get("Editor.unsavedTitle")),
               std::wstring(texts_->Get("Editor.reloadDiscards")),
               {},
               {{std::wstring(texts_->Get("Editor.discard")), false, true},
                {std::wstring(texts_->Get("Editor.cancel")), true, false, true}}},
              AlertPurpose::Reload);
}

void EditorView::ReloadNow()
{
    EndEditing();
    state_->ReportRefusal(state_->Reload());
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
    if (chosen && purpose == AlertPurpose::Reload)
    {
        if (*chosen == DiscardAndReload)
            ReloadNow();
        return false;
    }
    const bool leavesAfterSave = purpose == AlertPurpose::DeleteRecordsThenLeave;
    if (chosen && (purpose == AlertPurpose::DeleteRecords || leavesAfterSave))
    {
        // The save goes ahead; a failed one opens its own alert and the editor stays.
        const bool saved = *chosen == SaveAndDelete && WriteDocument();
        return saved && leavesAfterSave;
    }
    if (!chosen || purpose != AlertPurpose::Leave)
        return false;
    if (*chosen == Discard)
        return true;
    if (*chosen != Save || AskBeforeDeletingRecords(AlertPurpose::DeleteRecordsThenLeave))
        return false;
    // A failed save opens its own alert and the editor stays.
    return WriteDocument();
}

bool EditorView::AskBeforeDeletingRecords(const AlertPurpose purpose)
{
    const auto count = state_->RecordsDeletedBySave();
    if (count == 0)
        return false;
    // Cancel keeps the records and the unsaved edits; Enter saves.
    ShowAlert({AlertKind::Warning, std::wstring(texts_->Get("Editor.recordsDeletedTitle")),
               texts_->Format("Editor.recordsDeletedFormat", count),
               {},
               {{std::wstring(texts_->Get("Editor.cancel")), false, false, true},
                {std::wstring(Texts().save), true}}},
              purpose);
    return true;
}

bool EditorView::SaveDocument()
{
    return !AskBeforeDeletingRecords(AlertPurpose::DeleteRecords) && WriteDocument();
}

bool EditorView::WriteDocument()
{
    const bool creating = state_->Creating();
    // A refused or failed write names the document it was writing.
    const auto showStopped = [this, creating](const EditorMessage &reason)
    {
        const auto path = state_->Document().SourcePath();
        const std::wstring detail = path.empty() ? std::wstring{} : path.wstring() + L"\n";
        ShowFailure(AlertKind::Error, creating ? "Editor.createFailedTitle" : "Editor.saveFailedTitle",
                    creating ? "MusicSelect.createDifficultyError" : "Editor.saveFailedMessage",
                    detail + reason.Show(*texts_));
    };
    // A failed write comes back as a refusal, like the document's own.
    const std::optional<EditorWorkspace::SaveRefusal> refused = state_->Save();
    if (!refused)
        return true;
    const auto *failure = std::get_if<CreationFailure>(&*refused);
    if (!failure)
    {
        showStopped(std::get<EditorMessage>(*refused));
        return false;
    }
    if (failure->reason == Failure::WriteFailed)
    {
        showStopped(EditorMessage::Literal(failure->detail));
        return false;
    }
    // A name or folder the user can change is a field problem, not a stopped operation.
    if (failure->reason == Failure::InvalidMetadata)
    {
        ShowFailure(AlertKind::Error, "Editor.createFailedTitle", "MusicSelect.createDifficultyError",
                    utf8::ToWideLossy(failure->detail));
        return false;
    }
    const auto key = failure->reason == Failure::ExistingFolder ? "MusicSelect.createDifficultyExists"
                                                                : "MusicSelect.createDifficultyNameError";
    state_->SetStatus(EditorMessage::Keyed("Editor.errors.withDetail",
                                           {EditorMessage::Keyed(key), EditorMessage::Literal(failure->detail)}));
    return false;
}

void EditorView::Paste(bool includeBlanks)
{
    // The copied block is all-or-nothing, so a refusal or a failure changed nothing.
    const std::optional<EditorWorkspace::BlockRefusal> refused = state_->PasteSelection(includeBlanks);
    if (refused)
        ShowFailure(AlertKind::Warning, "Editor.pasteFailedTitle", "Editor.pasteFailedMessage",
                    RefusalText(*refused).Show(*texts_));
}

EditorMessage EditorView::RefusalText(const EditorWorkspace::BlockRefusal &refused)
{
    if (const auto *error = std::get_if<EditorMessage>(&refused))
        return *error;
    const auto &note = std::get<EditorWorkspace::RefusedNote>(refused);
    const auto &position = note.position;
    return EditorMessage::Keyed(note.formatKey,
                                {EditorMessage::Literal(std::to_string(position.measure + 1)),
                                 EditorMessage::Literal(Fraction(position.fraction))});
}

#include "EditorLayoutSetting.h"
#include "Diagnostics/GameLog.h"
#include "Submodules/EditorSupport.h"

EditorLayoutSetting::EditorLayoutSetting(OptionSettings &options, const TextCatalog &texts)
    : options_(options), texts_(texts), offered_(options.Values().editor)
{
}

void EditorLayoutSetting::Open(EditorWorkspace &workspace, EditorView &view)
{
    offered_ = options_->Values().editor;
    workspace.SetRowOrder(offered_.rowOrder);
    view.SetPreviewLive(offered_.previewLive);
}

void EditorLayoutSetting::Save(EditorWorkspace &workspace, const EditorView &view)
{
    EditorLayoutSettings shown = offered_;
    shown.rowOrder = workspace.RowOrder();
    shown.previewLive = view.PreviewLive();
    if (shown == offered_)
        return;
    offered_ = shown;
    auto values = options_->Values();
    values.editor.rowOrder = shown.rowOrder;
    values.editor.previewLive = shown.previewLive;
    if (const auto error = options_->Save(values))
    {
        game_log::Write("The editor settings were not saved: " + *error);
        workspace.SetStatus(editor_ui::Utf8(texts_->Format("Editor.settingsNotSavedFormat", editor_ui::Wide(*error))));
    }
}

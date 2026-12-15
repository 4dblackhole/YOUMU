#include "EditorRowOrderSetting.h"
#include "Submodules/EditorSupport.h"

EditorRowOrderSetting::EditorRowOrderSetting(OptionSettings &options, const TextCatalog &texts)
    : options_(options), texts_(texts), offered_(options.Values().editor.rowOrder)
{
}

void EditorRowOrderSetting::Open(EditorWorkspace &workspace)
{
    offered_ = options_->Values().editor.rowOrder;
    workspace.SetRowOrder(offered_);
}

void EditorRowOrderSetting::Save(EditorWorkspace &workspace)
{
    if (workspace.RowOrder() == offered_)
        return;
    offered_ = workspace.RowOrder();
    auto values = options_->Values();
    values.editor.rowOrder = offered_;
    if (const auto error = options_->Save(values))
        workspace.SetStatus(editor_ui::Utf8(texts_->Format("Editor.rowOrderNotSavedFormat", editor_ui::Wide(*error))));
}

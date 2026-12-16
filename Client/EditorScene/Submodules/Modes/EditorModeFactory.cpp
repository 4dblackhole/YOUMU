#include "EditorModeFactory.h"
#include "Taiko/TaikoEditorMode.h"

std::unique_ptr<IEditorMode> CreateEditorMode(const std::string_view id)
{
    if (id == "Taiko")
        return std::make_unique<TaikoEditorMode>();
    return nullptr;
}

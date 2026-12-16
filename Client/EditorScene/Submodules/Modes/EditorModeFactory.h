#pragma once
#include "IEditorMode.h"

// Select only an explicitly named supported mode: null for an empty or unknown id.
[[nodiscard]] std::unique_ptr<IEditorMode> CreateEditorMode(std::string_view id);

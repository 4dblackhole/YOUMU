#pragma once
#include "EditorOsuImport.h"
#include "Presentation/UiAlert.h"
#include <optional>

class TextCatalog;

// What the user is told when a placement ended: the difficulties that failed, and the placed ones that may differ from
// their osu! map (a tempo below 15 BPM is not exported). Nothing when every difficulty was placed as it is.
[[nodiscard]] std::optional<AlertContent> OsuImportAlert(const EditorOsuImportResult &result, const TextCatalog &texts);

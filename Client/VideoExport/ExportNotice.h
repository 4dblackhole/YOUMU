#pragma once

#include "Presentation/ToastStack.h"
#include "Texts/TextCatalog.h"
#include "VideoExport/ReplayExport.h"

#include <filesystem>

// The corner toast that tells how an export ended. folder opens when it is clicked.
[[nodiscard]] ToastContent ExportToast(const ReplayExportEnd &end, const TextCatalog &texts,
                                       const std::filesystem::path &folder);

#include "OsuImportAlert.h"
#include "SongSelectionText.h"
#include "Texts/TextCatalog.h"

std::optional<AlertContent> OsuImportAlert(const EditorOsuImportResult &result, const TextCatalog &texts)
{
    // A Cancel alone is no failure.
    const bool failed = !result.success && !result.message.empty();
    const bool differs = !result.differences.empty();
    if (!failed && !differs)
        return std::nullopt;
    AlertContent alert;
    alert.kind = failed ? AlertKind::Error : AlertKind::Warning;
    alert.title = texts.Get(failed ? "MusicSelect.importFailedTitle" : "MusicSelect.importDiffersTitle");
    if (failed)
        alert.message = texts.Get(result.changed ? "MusicSelect.importPartialMessage" : "MusicSelect.importFailedMessage");
    if (differs)
    {
        if (failed)
            alert.message += L"\n";
        alert.message += texts.Get("MusicSelect.importDiffersMessage");
    }
    // One line for each difficulty: first those that failed, then those that may differ.
    alert.detail = song_select::DecodeDisplayText((failed ? result.message : std::string{}) + result.differences);
    alert.buttons = {{std::wstring(texts.Get("Alert.ok")), true}};
    return alert;
}

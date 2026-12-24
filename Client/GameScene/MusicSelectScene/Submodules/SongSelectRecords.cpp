#include "MusicSelectView.h"
#include "SongSelectionText.h"

using namespace PhantomCore;

void MusicSelectView::OpenRecordFilter()
{
    LeaveSearch();
    records_.OpenFilter();
}

bool MusicSelectView::ProcessRecordFilterPanel(const InputState& input)
{
    if (!records_.FilterVisible()) return false;
    const auto actions = canvas_->TakeActions();
    records_.UpdateFilter(actions, input, keys_);
    if (!records_.FilterVisible()) inputRouter_.Reset(*canvas_);
    else inputRouter_.InvalidateHitTest();
    return true;
}

void MusicSelectView::UpdateRecords()
{
    records_.Update(selection_.SelectedPattern(), selection_.CurrentPlayOptions());
    if (auto error = records_.TakeDeleteError())
    {
        const auto text = [this](const char *key) { return std::wstring(texts_->Get(key)); };
        ShowAlert({AlertKind::Error, text("Records.deleteFailedTitle"), text("Records.deleteFailedMessage"),
                   song_select::DecodeDisplayText(*error), {{text("Alert.ok"), true}}});
    }
}

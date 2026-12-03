#include "MusicSelectView.h"
#include "Catalog/SongLayout.h"
#include "SongSelectionText.h"

using namespace PhantomCore;
using namespace song_select;

bool MusicSelectView::ProcessSongMenu(const InputState &input)
{
    const bool rightPressed = input.WasMouseButtonPressed(MouseButton::Right);
    const bool canOpen = rightPressed && !options_.IsVisible() && !selection_.CatalogLoading();
    if (canOpen)
    {
        // A record row has no menu: the right-click asks at once whether to delete that record (user request).
        if (const auto record = records_.RecordAt(inputRouter_.HoveredNode().value_or(NodeId{})))
        {
            AskToDeleteRecord(*record);
            static_cast<void>(canvas_->TakeActions());
            return true;
        }
        if (const auto target = songList_.ContextTargetAt(inputRouter_.HoveredNode().value_or(NodeId{})))
        {
            OpenSongMenu(*target);
            static_cast<void>(canvas_->TakeActions());
            return true;
        }
    }
    if (!songMenu_.IsOpen())
        return false;
    for (const Action &action : canvas_->TakeActions())
    {
        if (const auto item = songMenu_.ProcessAction(action))
        {
            RunSongMenuItem(*item);
            inputRouter_.Reset(*canvas_);
            return true;
        }
    }
    // A press anywhere but the menu, or Esc, closes it and does nothing else.
    const bool pressed = input.WasMouseButtonPressed(MouseButton::Left) || rightPressed;
    const bool elsewhere = pressed && !songMenu_.Contains(inputRouter_.HoveredNode().value_or(NodeId{}));
    if (elsewhere || input.WasKeyPressed(VK_ESCAPE))
    {
        songMenu_.Close();
        inputRouter_.Reset(*canvas_);
    }
    return true;
}

void MusicSelectView::OpenSongMenu(const SongListView::ContextTarget &target)
{
    LeaveSearch();
    tooltip_.Hide();
    // A right-click selects what it lands on, like a left click, without starting it.
    if (target.visiblePosition != selection_.FocusedPosition())
        SelectVisibleSong(target.visiblePosition);
    if (target.pattern && *target.pattern != selection_.PatternIndex())
        SelectPattern(*target.pattern);
    RefreshSearchPresentation();
    const bool onDifficulty = target.pattern.has_value();
    std::vector<SongMenuItem> items{SongMenuItem::NewDifficulty};
    // The editor's song select opens a difficulty with a click already.
    if (onDifficulty && purpose_ == SongSelectPurpose::Gameplay)
        items.push_back(SongMenuItem::Edit);
    if (onDifficulty)
        items.push_back(SongMenuItem::DeleteDifficulty);
    items.push_back(SongMenuItem::DeleteSong);
    items.push_back(SongMenuItem::OpenFolder);
    if (selection_.SelectedPattern() != nullptr)
        items.push_back(SongMenuItem::Collections);
    songMenu_.Open(canvasPointer_.value_or(Point{}), std::move(items));
}

void MusicSelectView::RunSongMenuItem(const SongMenuItem item)
{
    const auto *song = selection_.FocusedSong();
    if (song == nullptr)
        return;
    switch (item)
    {
    case SongMenuItem::NewDifficulty:
        command_ = SongSelectCommand::CreateDifficulty;
        return;
    case SongMenuItem::Edit:
        command_ = SongSelectCommand::EditPattern;
        return;
    case SongMenuItem::Collections:
        OpenFavoritesPanel();
        return;
    case SongMenuItem::OpenFolder:
        folderToOpen_ = SongLayout::SongFolderOfMusic(song->metadataPath).value_or(std::filesystem::path{});
        command_ = SongSelectCommand::OpenFolder;
        return;
    case SongMenuItem::DeleteDifficulty:
        AskToDelete(*song, selection_.PatternIndex());
        return;
    case SongMenuItem::DeleteSong:
        AskToDelete(*song, std::nullopt);
        return;
    }
}

void MusicSelectView::AskToDelete(const SongCatalogEntry &song, const std::optional<std::size_t> pattern)
{
    OpenAlert(deletionPrompt_.AskForSong(song, pattern, selection_.Notation(), settings_.SongsRoot()));
}

void MusicSelectView::AskToDeleteRecord(const PlayRecord &record)
{
    // The detail names the chart, then what tells this play apart from the others.
    std::wstring chart;
    const auto *song = selection_.FocusedSong();
    const auto *const pattern = selection_.SelectedPattern();
    if (song != nullptr && pattern != nullptr)
        chart = SongTitle(*song, selection_.Notation()) + L" [" + PatternName(*pattern, selection_.Notation()) + L"]\n";
    OpenAlert(deletionPrompt_.AskForRecord(record.id, chart + records_.DescribeRecord(record)));
}

void MusicSelectView::AnswerDeletion(const std::optional<std::size_t> chosen)
{
    auto approved = deletionPrompt_.Answer(chosen);
    if (approved.record)
        records_.DeleteRecord(*approved.record);
    if (!approved.files)
        return;
    approvedDeletion_ = std::move(approved.files);
    command_ = SongSelectCommand::DeleteFiles;
}

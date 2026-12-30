#include "MusicSelectView.h"
#include "SongSelectionText.h"
#include <algorithm>
#include <iterator>
#include <utility>

using namespace PhantomCore;
using namespace song_select;

bool MusicSelectView::ProcessSongMenu(const InputState &input)
{
    const bool rightPressed = input.WasMouseButtonPressed(MouseButton::Right);
    const bool canOpen = rightPressed && !options_->IsOpen() && !selection_.CatalogLoading();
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
    // The menu takes a left press outside it, the wheel (it scrolls the list below) and Esc itself; a right press
    // elsewhere closes it here and does nothing else, while one on the menu keeps it.
    if (!rightPressed || !songMenu_.IsOpen() || songMenu_.Contains(inputRouter_.HoveredNode()))
        return false;
    songMenu_.Close();
    static_cast<void>(canvas_->TakeActions());
    inputRouter_.Reset(*canvas_);
    return true;
}

bool MusicSelectView::ProcessSongMenuAction(const Action &action)
{
    const auto item = songMenu_.ProcessAction(action);
    if (!item || *item >= songMenuEntries_.size())
        return false;
    (this->*songMenuEntries_[*item].run)();
    inputRouter_.Reset(*canvas_);
    return true;
}

void MusicSelectView::OpenSongMenu(const SongListView::ContextTarget &target)
{
    LeaveSearch();
    tooltip_->Hide();
    // A right-click selects what it lands on, like a left click, without starting it.
    if (target.visiblePosition != selection_.FocusedPosition())
        SelectVisibleSong(target.visiblePosition);
    if (target.pattern && *target.pattern != selection_.PatternIndex())
        SelectPattern(*target.pattern);
    RefreshSearchPresentation();
    const auto *const song = selection_.FocusedSong();
    const bool ownSong = song != nullptr && !song->osu; // .osu files are only read.
    songMenuEntries_.clear();
    if (ownSong)
        AddOwnSongEntries(target.pattern.has_value());
    else
        songMenuEntries_.push_back({{"SongMenu.import"}, target.pattern ? &MusicSelectView::AskToImportDifficulty
                                                                        : &MusicSelectView::AskToImportSong});
    songMenuEntries_.push_back({{"SongMenu.openFolder", true}, &MusicSelectView::AskToOpenFolder});
    if (selection_.SelectedPattern() != nullptr)
        songMenuEntries_.push_back({{"SongMenu.collections"}, &MusicSelectView::OpenFavoritesPanel});
    std::vector<SongContextMenu::Item> items;
    for (const auto &entry : songMenuEntries_)
        items.push_back(entry.item);
    songMenu_.Open(canvasPointer_.value_or(Point{}), items);
}

void MusicSelectView::AddOwnSongEntries(const bool onDifficulty)
{
    songMenuEntries_.push_back({{"SongMenu.newDifficulty"}, &MusicSelectView::AskForNewDifficulty});
    if (onDifficulty && features_.editItem)
        songMenuEntries_.push_back({{"SongMenu.edit"}, &MusicSelectView::AskToEdit});
    if (onDifficulty)
        songMenuEntries_.push_back({{"SongMenu.deleteDifficulty"}, &MusicSelectView::AskToDeleteDifficulty});
    songMenuEntries_.push_back({{"SongMenu.deleteSong"}, &MusicSelectView::AskToDeleteSong});
}

void MusicSelectView::AskToImportDifficulty()
{
    if (const auto *const chart = selection_.SelectedPattern())
        command_ = SongSelectCommand::ImportListed{{chart->patternPath}};
}

void MusicSelectView::AskToImportSong()
{
    const auto *const song = selection_.FocusedSong();
    if (song == nullptr)
        return;
    SongSelectCommand::ImportListed command;
    std::ranges::transform(song->patterns, std::back_inserter(command.files), &SongCatalogPattern::patternPath);
    command_ = std::move(command);
}

void MusicSelectView::AskToOpenFolder()
{
    if (const auto *const song = selection_.FocusedSong())
        command_ = SongSelectCommand::OpenFolder{song->folder};
}

void MusicSelectView::AskToDeleteDifficulty()
{
    if (const auto *const song = selection_.FocusedSong())
        AskToDelete(*song, selection_.PatternIndex());
}

void MusicSelectView::AskToDeleteSong()
{
    if (const auto *const song = selection_.FocusedSong())
        AskToDelete(*song, std::nullopt);
}

void MusicSelectView::AskToDelete(const SongCatalogEntry &song, const std::optional<std::size_t> pattern)
{
    OpenAlert(deletionPrompt_.AskForSong(song, pattern, selection_.Notation(), song.songsRoot));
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
    if (approved.files)
        command_ = SongSelectCommand::DeleteFiles{std::move(*approved.files)};
}

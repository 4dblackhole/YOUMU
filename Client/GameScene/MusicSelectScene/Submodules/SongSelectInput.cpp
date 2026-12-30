#include "MusicSelectView.h"
#include "Presentation/SceneWheel.h"
#include "Mode/PlayGameModeFactory.h"
#include "SongSelectLayout.h"
#include "SongSelectionText.h"

using namespace PhantomCore;

using namespace song_select;

PointerInput MusicSelectView::CanvasPointerInput(const InputState &input)
{
    canvasPointer_ = input.IsMouseInsideWindow()
                         ? MapScreenPointer(
                               {static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
                               window_.Pixels(), *canvas_)
                         : std::nullopt;
    PointerInput pointer{};
    pointer.available = canvasPointer_.has_value();
    pointer.position = canvasPointer_.value_or(Point{});
    pointer.leftButtonDown = input.IsMouseButtonDown(MouseButton::Left);
    pointer.leftButtonPressed = input.WasMouseButtonPressed(MouseButton::Left);
    pointer.leftButtonReleased = input.WasMouseButtonReleased(MouseButton::Left);
    // The wheel reaches the scroll views under the pointer (the song list, the folder tabs, an open drop-down list),
    // also beside the open options drawer, unless a panel or the drawer under the pointer owns it; the drawer and the
    // panels' lists read the wheel themselves.
    const bool listOpen = canvas_->Overlays().KeyboardHeldBy(OverlayTier::Popup);
    const bool wheelOwned = !listOpen && (IsSelectionModalVisible() || options_->TakesWheelAt(canvasPointer_));
    pointer.wheelDelta = wheelOwned ? 0.0F : SceneWheelDelta(input);
    pointer.timestampTicks = LatestPointerTimestamp(input);
    return pointer;
}

// While the alert is open it answers every key and the pointer reaches only its Canvas layer;
// queued actions of the controls under it are dropped. Its answer (a click through ProcessActions, or a key) is
// taken in the same frame, so a closed alert holds none.
bool MusicSelectView::ProcessAlert(const InputState &input)
{
    if (!alert_->IsOpen())
        return false;
    inputRouter_.Process(*canvas_, CanvasPointerInput(input));
    alert_->ProcessActions(canvas_->TakeActions());
    AnswerDeletion(alert_->Update(input));
    if (!alert_->IsOpen())
        inputRouter_.Reset(*canvas_);
    return true;
}

void MusicSelectView::FollowPanels(const InputState &input)
{
    const bool changed = seenPanels_.TakeChanged({playOptionsPanel_ ? playOptionsPanel_->Revision() : 0,
                                                  difficultyPanel_ ? difficultyPanel_->Revision() : 0,
                                                  records_.FilterRevision(), favoritesPanel_.Revision(),
                                                  osuImportPanel_.Revision()});
    // What input does to an open panel (a scroll, a list opened or closed, a button that turned off, a drag) is not told
    // apart: any of it counts, a button still held too. The song filter's controls stay where they are while it is open.
    const bool open = IsSelectionModalVisible() && !filterPanel_.IsVisible();
    const bool event = !input.Events().empty() || !input.TextEvents().empty();
    const bool acted = open && (event || input.IsMouseButtonDown(MouseButton::Left));
    // Input is answered after this look, and a control such as a tab group places its nodes only in the Canvas's Update:
    // both are looked for in the next Update.
    const bool before = std::exchange(panelsStirred_, changed || acted);
    if (changed || before)
        inputRouter_.InvalidateHitTest();
}

void MusicSelectView::ProcessPointer(const InputState &input, const double deltaSeconds)
{
    FollowPanels(input);
    auto pointer = CanvasPointerInput(input);
    pointer.elapsedSeconds = deltaSeconds;
    inputRouter_.Process(*canvas_, pointer);
    if (const auto field = options_->TakeFocusRequest())
        ui_modal::FocusField(keyboardRouter_, *canvas_, *field, textInput_.Get());
    // A press on the search field focuses it; a press elsewhere blurs it and still reaches what it hit.
    const KeyboardCanvas keyboardCanvas{canvas_.Get(), &inputRouter_, {}};
    keys_ = keyboardRouter_.Process({&keyboardCanvas, 1}, {input.TextEvents(), textInput_.Get()});
    // What was typed in this Update filters the list in this Update.
    SynchronizeSearchText();
    // The wheel or a bar drag routed above may have moved the list.
    songList_.FollowScroll();
}

bool MusicSelectView::ProcessActions()
{
    // The first action a control answers ends the frame's action handling with that answer. The options drawer still
    // hears every action of its own: a slider's last move and its release can come in one Update, and only the
    // release saves.
    std::optional<bool> answer;
    for (const Action &action : canvas_->TakeActions())
    {
        if (ApplyOptionsAction(action))
            answer = answer.value_or(true);
        else if (!answer)
            answer = ProcessAction(action);
    }
    return answer.value_or(false);
}

std::optional<bool> MusicSelectView::ProcessAction(const Action &action)
{
    if (ProcessSongMenuAction(action))
        return true;
    if (const auto answer = ProcessOptionsAction(action))
        return answer;
    if (options_->IsOpen())
        return std::nullopt;
    if (const auto answer = ProcessBrowserAction(action))
        return answer;
    if (action.Type() != ActionType::Clicked)
        return std::nullopt;
    if (const auto answer = ProcessFooterAction(action))
        return answer;
    return ProcessListAction(action);
}

bool MusicSelectView::ApplyOptionsAction(const Action &action)
{
    if (!options_->ProcessAction(action))
        return false;
    // A language or notation choice shows at once; the drawer's other options (a volume drag's every move among
    // them) change nothing the screen shows.
    FollowTextsAndNotation();
    return true;
}

std::optional<bool> MusicSelectView::ProcessOptionsAction(const Action &action)
{
    if (parts_->footer.IsOptions(action))
    {
        LeaveSearch();
        options_->Toggle();
        inputRouter_.Reset(*canvas_);
        return true;
    }
    if (parts_->footer.IsPlayOptions(action))
    {
        OpenPlayOptions();
        return true;
    }
    if (parts_->footer.IsDifficulty(action))
    {
        command_ = SongSelectCommand::ShowDifficulty{};
        return true;
    }
    return std::nullopt;
}

std::optional<bool> MusicSelectView::ProcessBrowserAction(const Action &action)
{
    // Enter and Escape in the search field end editing; the field's other reports need nothing here.
    if (parts_->browser.Search().IsInput(action))
    {
        const bool leaves = action.Type() == ActionType::TextSubmitted || action.Type() == ActionType::TextCanceled;
        if (!leaves)
            return std::nullopt;
        LeaveSearch();
        return false;
    }
    if (const auto tab = favoriteTabs_.ProcessAction(action))
    {
        selection_.SelectFavoriteFolder(tab->folder);
        ShowRebuiltSongs();
        return true;
    }
    if (favoriteTabs_.IsManageAction(action))
    {
        OpenFavoritesPanel();
        return true;
    }
    if (parts_->importButton && parts_->importButton->IsClick(action))
    {
        LeaveSearch();
        command_ = SongSelectCommand::ConvertOsu{};
        return true;
    }
    if (parts_->browser.IsFilterClick(action))
    {
        LeaveSearch();
        filterPanel_.Open(selection_.Filter(), selection_.Catalog());
        return true;
    }
    if (const auto mode = parts_->footer.ChosenMode(action))
    {
        selection_.SetMode(*mode);
        RefreshPlayOptionsBadge(); // The badge counts the selected mode's own options.
        return true;
    }
    if (const auto item = parts_->browser.ChosenSongFolder(action))
    {
        ShowSongFolder(*item);
        return false;
    }
    if (const auto sort = parts_->browser.ChosenSort(action))
    {
        selection_.SetSort(*sort);
        ShowRebuiltSongs();
        return false;
    }
    return std::nullopt;
}

std::optional<bool> MusicSelectView::ProcessFooterAction(const Action &action)
{
    if (auto click = records_.ProcessAction(action))
        return std::visit([this](auto &kind) { return OnRecordClick(kind); }, *click);
    if (parts_->footer.IsBack(action))
    {
        command_ = SongSelectCommand::Back{};
        return true;
    }
    if (parts_->footer.IsGo(action))
    {
        command_ = SongSelectCommand::Launch{};
        return true;
    }
    if (parts_->browser.Search().IsClick(action))
    {
        FocusSearch(false);
        RefreshSearchPresentation();
        return false;
    }
    return std::nullopt;
}

bool MusicSelectView::OnRecordClick(const SongRecordView::FilterClicked &)
{
    OpenRecordFilter();
    return true;
}

bool MusicSelectView::OnRecordClick(const SongRecordView::PageTurned &)
{
    return true;
}

bool MusicSelectView::OnRecordClick(SongRecordView::RecordClicked &click)
{
    command_ = SongSelectCommand::OpenRecord{std::move(click.record)};
    return true;
}

std::optional<bool> MusicSelectView::ProcessListAction(const Action &action)
{
    const auto click = songList_.ProcessAction(action);
    if (!click)
        return std::nullopt;
    LeaveSearch();
    const bool answer = std::visit([this](const auto &kind) { return OnListClick(kind); }, *click);
    RefreshSearchPresentation();
    return answer;
}

bool MusicSelectView::OnListClick(const SongListView::CreateDifficultyClicked &click)
{
    SelectVisibleSong(click.visiblePosition);
    // The plus starts a new difficulty for its song; osu! import is the left column's button.
    command_ = SongSelectCommand::CreateDifficulty{};
    return true;
}

bool MusicSelectView::OnListClick(const SongListView::SongClicked &click)
{
    SelectVisibleSong(click.visiblePosition);
    return false;
}

bool MusicSelectView::OnListClick(const SongListView::PatternClicked &click)
{
    // Clicking another difficulty selects it; clicking the selected one starts it.
    const bool start = selection_.PatternIndex() == click.pattern;
    SelectPattern(click.pattern);
    if (start)
        command_ = SongSelectCommand::Launch{};
    return start;
}

void MusicSelectView::OpenPlayOptions()
{
    LeaveSearch();
    // The panel shows the options of the mode the selector names besides the common ones, and turns BPM and
    // multipliers into each other through the selected chart's base BPM.
    if (!options_->IsOpen())
    {
        const SongCatalogPattern *const pattern = selection_.SelectedPattern();
        PlayOptionsSubject subject{selection_.Mode(), ModeOptionDefinitions(selection_.Mode()), std::nullopt,
                                   CanAutoPlay(selection_.Mode())};
        if (pattern != nullptr)
        {
            subject.baseBpm = pattern->pattern.baseBpm;
            subject.canExportAuto = CanAutoPlay(pattern->pattern.mode);
        }
        playOptionsPanel_->Open(selection_.CurrentPlayOptions(), std::move(subject));
    }
    inputRouter_.Reset(*canvas_);
}

bool MusicSelectView::ProcessKeyboard(const InputState &input)
{
    if (options_->IsOpen())
    {
        return false;
    }
    const bool controlDown = input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    if (controlDown && input.WasKeyPressed(static_cast<std::uint16_t>('F')))
    {
        FocusSearch(true);
        return false;
    }
    // The keys below (Escape, arrows, Enter, Space) are a focused field's, IME commits and cancels included.
    if (keys_.Captures(VK_ESCAPE))
        return false;
    if (input.WasKeyPressed(VK_ESCAPE))
    {
        command_ = SongSelectCommand::Back{};
        return true;
    }
    if (selection_.VisibleSongs().empty())
    {
        return false;
    }

    if (input.WasKeyPressed(VK_LEFT))
    {
        MoveSongFocus(-1);
    }
    else if (input.WasKeyPressed(VK_RIGHT))
    {
        MoveSongFocus(1);
    }
    else if (input.WasKeyPressed(VK_UP))
    {
        MoveDifficultyFocus(-1);
    }
    else if (input.WasKeyPressed(VK_DOWN))
    {
        MoveDifficultyFocus(1);
    }

    if (input.WasKeyPressed(VK_RETURN) || input.WasKeyPressed(VK_SPACE))
    {
        command_ = SongSelectCommand::Launch{};
        return true;
    }
    return false;
}

void MusicSelectView::MoveSongFocus(const int delta)
{
    selection_.MoveSongFocus(delta);
    RefreshSelection();
}

void MusicSelectView::MoveDifficultyFocus(const int delta)
{
    const auto previousSong = selection_.FocusedPosition();
    const auto previousPattern = selection_.PatternIndex();
    selection_.MoveDifficultyFocus(delta);
    if (previousSong != selection_.FocusedPosition())
        RefreshSelection();
    else if (previousPattern != selection_.PatternIndex())
        SelectPattern(selection_.PatternIndex());
}

void MusicSelectView::SelectVisibleSong(const std::size_t visiblePosition)
{
    selection_.SelectVisibleSong(visiblePosition);
    RefreshSelection();
}

void MusicSelectView::SelectPattern(const std::size_t index)
{
    selection_.SelectPattern(index);
    songList_.RefreshPatternSelection();
    RefreshSelectionPresentation();
}

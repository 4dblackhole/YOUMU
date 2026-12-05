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
                               {static_cast<float>(width_), static_cast<float>(height_)}, *canvas_)
                         : std::nullopt;
    PointerInput pointer{};
    pointer.available = canvasPointer_.has_value();
    pointer.position = canvasPointer_.value_or(Point{});
    pointer.leftButtonDown = input.IsMouseButtonDown(MouseButton::Left);
    pointer.leftButtonPressed = input.WasMouseButtonPressed(MouseButton::Left);
    pointer.leftButtonReleased = input.WasMouseButtonReleased(MouseButton::Left);
    pointer.wheelDelta = SceneWheelDelta(input);
    pointer.timestampTicks = LatestPointerTimestamp(input);
    return pointer;
}

// While the alert is open it answers every key and the pointer reaches only its Canvas layer;
// queued actions of the controls under it are dropped.
bool MusicSelectView::ProcessAlert(const InputState &input)
{
    if (!alert_->IsOpen())
    {
        // A click routed outside this frame may have answered (and closed) the alert already.
        const auto answer = alert_->Update(input);
        if (!answer)
            return false;
        AnswerDeletion(answer);
        inputRouter_.Reset(*canvas_);
        return true;
    }
    inputRouter_.Process(*canvas_, CanvasPointerInput(input));
    static_cast<void>(canvas_->TakeActions());
    AnswerDeletion(alert_->Update(input));
    if (!alert_->IsOpen())
        inputRouter_.Reset(*canvas_);
    return true;
}

void MusicSelectView::ProcessPointer(const InputState &input)
{
    const auto pointer = CanvasPointerInput(input);
    inputRouter_.Process(*canvas_, pointer);
    // A press on the search field focuses it; a press elsewhere blurs it and still reaches what it hit.
    const KeyboardCanvas keyboardCanvas{canvas_, &inputRouter_, {}};
    keys_ = keyboardRouter_.Process({&keyboardCanvas, 1}, {input.TextEvents(), textInput_});
    // What was typed in this Update filters the list in this Update.
    SynchronizeSearchText();
    songList_.TrackScrollbar(canvasPointer_, pointer.leftButtonDown);
    favoriteTabs_.TrackScrollbar(canvasPointer_, pointer.leftButtonDown);

    // The wheel scrolls tabs first, then the song list, unless an overlay owns the pointer.
    const bool overlayOpen = IsSelectionModalVisible() || options_->IsVisible();
    bool tabsScrolled = false;
    if (!overlayOpen && SceneWheelDelta(input) != 0)
    {
        tabsScrolled = canvasPointer_ && favoriteTabs_.Scroll(*canvasPointer_, SceneWheelDelta(input));
    }
    if (tabsScrolled || overlayOpen || !canvasPointer_.has_value())
        return;
    const auto *viewport = songList_.Viewport();
    if (viewport != nullptr && viewport->BoundsInCanvas().Contains(*canvasPointer_) &&
        std::abs(SceneWheelDelta(input)) > 0.0F)
        songList_.ScrollBy(-SceneWheelDelta(input) * layout::ScrollStep);
}

bool MusicSelectView::ProcessActions()
{
    // The first action a control answers ends the frame's action handling with that answer.
    for (const Action &action : canvas_->TakeActions())
        if (const auto answer = ProcessAction(action))
            return *answer;
    return false;
}

std::optional<bool> MusicSelectView::ProcessAction(const Action &action)
{
    if (const auto answer = ProcessOptionsAction(action))
        return answer;
    if (options_->IsVisible())
        return std::nullopt;
    if (const auto answer = ProcessBrowserAction(action))
        return answer;
    if (action.Type() != ActionType::Clicked)
        return std::nullopt;
    if (const auto answer = ProcessFooterAction(action))
        return answer;
    return ProcessListAction(action);
}

std::optional<bool> MusicSelectView::ProcessOptionsAction(const Action &action)
{
    if (options_->ProcessAction(action))
    {
        ApplyTexts();
        songList_.Rebuild();
        return true;
    }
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
    if (auto folder = favoriteTabs_.ProcessAction(action))
    {
        selection_.SelectFavoriteFolder(*folder);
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
    // The panel shows the options of the mode the selector names besides the common ones.
    if (!options_->IsVisible())
        playOptionsPanel_->Open(selection_.CurrentPlayOptions(), ModeOptionDefinitions(selection_.Mode()));
    inputRouter_.Reset(*canvas_);
}

bool MusicSelectView::ProcessKeyboard(const InputState &input)
{
    if (options_->IsVisible())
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

#include "MusicSelectView.h"
#include "Contract/ContractFailure.h"
#include "Mode/PlayGameModeFactory.h"
#include "Presentation/BackgroundLayout.h"
#include "SongSelectLayout.h"
#include "SongSelectionText.h"
#include "Texts/GameScene/MusicSelectScene/MusicSelectTexts.h"

using namespace PhantomCore;

using namespace song_select;

namespace
{
    [[nodiscard]] std::wstring LaunchErrorText(
        const SongSelectionState &selection,
        const MusicSelectTextSet &text)
    {
        using Kind = SongSelectionState::LaunchErrorKind;
        if (!selection.Error())
        {
            return {};
        }

        const auto &error = *selection.Error();
        const std::wstring_view prefix = error.kind == Kind::Catalog           ? text.catalogErrorPrefix
                                         : error.kind == Kind::UnsupportedMode ? text.unsupportedModePrefix
                                                                               : text.patternErrorPrefix;
        const std::wstring detail =
            error.detail.empty() ? std::wstring(text.unknownChartError) : DecodeDisplayText(error.detail);
        return std::wstring(prefix) + detail;
    }
} // namespace

MusicSelectView::Parts::Parts(Visual2DCanvas &canvas, const SongSelectUi &ui, SongBackgroundPreview &artwork,
                              const SongSelectionState &selection, const SongSelectFeatures &features)
    : board(canvas, std::string(features.boardName), ui, artwork), information(board.Node(), ui, artwork),
      browser(board.Node(), ui, selection.Sort(), selection.SearchText()),
      footer(board.Node(), ui, features.playControls)
{
    if (features.chartAdding)
        importButton.emplace(board.Node(), ui);
}

void MusicSelectView::Initialize(const EngineServices &services)
{
    window_.Borrow(*services.window);
    textInput_ = Borrowed<ITextInputHost>(services.textInput);
    canvasHandle_ = screenVisuals_->CreateOwnedCanvas(
        {layout::CanvasSize, CanvasScaleMode::FixedHeight});
    canvas_ = Borrowed<Visual2DCanvas>(canvasHandle_.Get());
    if (canvas_ == nullptr)
    {
        FailContract("Failed to create the Lobby screen Canvas.");
    }

    tooltip_.emplace(*canvas_, theme_->Tooltip());
    parts_.emplace(*canvas_, SongSelectUi{screenVisuals_, *skin_, *theme_, *texts_, *tooltip_}, artwork_,
                   selection_, features_);
    auto &browser = parts_->browser;
    songList_.Attach(*canvas_, inputRouter_, browser.Viewport());
    songList_.SetTooltip(*tooltip_);
    if (features_.records)
        records_.InitializeContent(parts_->board.Node());
    records_.SetTooltip(*tooltip_);
    favoriteTabs_.Initialize(browser.Node(), *screenVisuals_, *texts_);
    options_.emplace(*canvas_, *services.audio, *texts_, *settings_, *skin_, *theme_, services.windowControl,
                     screenVisuals_.Get());
    filterPanel_.Initialize(*canvas_, *texts_, *skin_, screenVisuals_.Get());
    if (features_.playControls)
    {
        playOptionsPanel_.emplace(*canvas_, *texts_, *skin_, *theme_, screenVisuals_.Get());
        difficultyPanel_.emplace(*canvas_, *texts_, *skin_, *theme_, screenVisuals_.Get());
    }
    favoritesPanel_.Initialize(*canvas_, *texts_, *skin_, *theme_, screenVisuals_.Get());
    osuImportPanel_.Initialize(*canvas_, *texts_);
    if (features_.records)
        records_.InitializeFilter(*canvas_);
    songMenu_.Initialize(*canvas_, *texts_, *theme_);
    alert_.emplace(*canvas_, *skin_, *theme_, screenVisuals_.Get());
    ApplyTexts();
    UpdateResponsiveLayout();
    selection_.SetNotation(settings_->Values().notation);
    ShowRebuiltSongs();
    HoldSearchFocus();
}

std::optional<SongSelectCommand::Any> MusicSelectView::Update(const InputState &rawInput,
                                           const double deltaSeconds)
{
    command_.reset();
    keys_ = {};
    if (!canvas_)
        return std::nullopt;
    artwork_.Update(deltaSeconds);
    parts_->information.FitMeasuredText();
    if (ProcessAlert(rawInput))
    {
        HoldSearchFocus();
        return std::exchange(command_, std::nullopt);
    }
    // While an open drop-down list holds the keyboard the routers give it the keys and the wheel (ProcessPointer
    // takes rawInput); the screen keeps updating, its own handlers without them.
    std::optional<InputState> keyless;
    if (canvas_->Overlays().KeyboardHeldBy(OverlayTier::Popup))
        keyless.emplace(rawInput.WithoutKeysOrWheel());
    const InputState &input = keyless ? *keyless : rawInput;
    SynchronizeSearchText();
    FollowTextsAndNotation();
    UpdateRecords();
    records_.AnimateLamps(deltaSeconds);
    options_->Update(deltaSeconds);
    if (parts_->board.SetShift(options_->ScreenShift()))
        inputRouter_.InvalidateHitTest();
    const bool controlDown =
        input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    const bool optionsShortcut = controlDown && input.WasKeyPressed(static_cast<std::uint16_t>('O'));
    if (!IsSelectionModalVisible() && !options_->OwnsKeyboard() && optionsShortcut)
        options_->Toggle();
    // F1 opens Play options straight away (game song select only). The opening frame ends here so the
    // panel does not also read this F1 as its close key.
    const bool playOptionsShortcut = parts_->footer.HasPlayOptions() && input.WasKeyPressed(VK_F1);
    if (playOptionsShortcut && !IsSelectionModalVisible() && !options_->IsOpen())
    {
        OpenPlayOptions();
        HoldSearchFocus();
        return std::exchange(command_, std::nullopt);
    }
    ProcessPointer(rawInput, deltaSeconds);
    // Hints rest while a panel, the options drawer or the right-click menu covers the screen.
    const bool covered = IsSelectionModalVisible() || options_->IsOpen() || songMenu_.IsOpen();
    songList_.RefreshNameHints();
    tooltip_->Update(input, inputRouter_, !covered);
    // Panels are processed in order; the first one that consumes input stops the rest.
    if (ProcessOsuImportPanel(input))
    {
        HoldSearchFocus();
        return std::exchange(command_, std::nullopt);
    }
    const bool panelConsumed =
        ProcessPlayOptionsPanel(input) || ProcessRecordFilterPanel(input) || ProcessFavoritesPanel(input);
    if (panelConsumed || ProcessDifficultyPanel(input) || ProcessFilterPanel(input))
    {
        HoldSearchFocus();
        return std::exchange(command_, std::nullopt);
    }
    if (options_->ProcessInput(input, canvasPointer_, inputRouter_.HoveredNode().value_or(NodeId{}), inputRouter_, keys_))
    {
        // The drawer took this frame's input; only its own actions (a list's choice among them) still count.
        for (const Action &action : canvas_->TakeActions())
            static_cast<void>(ApplyOptionsAction(action));
        HoldSearchFocus();
        return std::exchange(command_, std::nullopt);
    }
    if (ProcessSongMenu(input))
    {
        HoldSearchFocus();
        return std::exchange(command_, std::nullopt);
    }
    if (!ProcessActions())
        ProcessKeyboard(input);
    HoldSearchFocus();
    return std::exchange(command_, std::nullopt);
}

void MusicSelectView::SetVisible(const bool visible)
{
    visible_ = visible;
    if (!visible && canvas_ != nullptr)
    {
        CloseCovers();
        // Whatever field has the keyboard (search or a panel's) commits and gives it up, which detaches the IME
        // before the next Scene (play takes no text).
        keyboardRouter_.Blur();
        alert_->Hide();
        deletionPrompt_.Drop();
        records_.KeepPage();
    }
    if (visible)
        records_.Invalidate();
    static_cast<void>(canvasHandle_.SetVisible(visible));
    HoldSearchFocus();
}

void MusicSelectView::CloseCovers()
{
    songMenu_.Close();
    filterPanel_.Close();
    favoritesPanel_.Close();
    osuImportPanel_.Close();
    records_.CloseFilter();
    if (playOptionsPanel_)
        playOptionsPanel_->Dismiss();
    if (difficultyPanel_)
        difficultyPanel_->Dismiss();
    tooltip_->Hide();
    canvas_->Overlays().CloseAll();
}

void MusicSelectView::OnResize(std::uint32_t, std::uint32_t)
{
    if (canvas_ != nullptr)
    {
        UpdateResponsiveLayout();
        records_.Invalidate();
        songList_.Rebuild();
        songList_.EnsureFocusedVisible();
        inputRouter_.InvalidateHitTest();
    }
}

void MusicSelectView::Shutdown() noexcept
{
    window_.Release();
    alert_.reset();
    songMenu_.Shutdown();
    playOptionsPanel_.reset();
    difficultyPanel_.reset();
    records_.Shutdown();
    filterPanel_.Shutdown();
    favoritesPanel_.Shutdown();
    osuImportPanel_.Shutdown();
    favoriteTabs_.Shutdown();
    if (canvas_ != nullptr)
    {
        keyboardRouter_.Reset();
        inputRouter_.Reset(*canvas_);
    }
    options_.reset();
    canvasPointer_.reset();
    songList_.Shutdown();
    artwork_.Reset();
    parts_.reset();
    tooltip_.reset();
    canvas_.Reset();
    canvasHandle_.Reset();
}

void MusicSelectView::ShowAlert(AlertContent content)
{
    if (canvas_ == nullptr)
        FailContract("Song select must be initialized before it shows an alert.");
    // A delete waiting for its answer is dropped: only the confirmation that asked about it may approve it.
    deletionPrompt_.Drop();
    OpenAlert(std::move(content));
}

void MusicSelectView::OpenAlert(AlertContent content)
{
    // The right-click menu closes (the alert closes lists, menus and hints too); a dialog open below stays there,
    // under the alert, and goes on once the alert is answered.
    songMenu_.Close();
    tooltip_->Hide();
    inputRouter_.Reset(*canvas_);
    alert_->Show(std::move(content));
    HoldSearchFocus();
}

void MusicSelectView::RebuildVisibleSongs()
{
    selection_.RebuildVisibleSongs();
    ShowRebuiltSongs();
}

void MusicSelectView::RelistInPlace()
{
    selection_.RebuildVisibleSongs();
    ShowRebuiltSongsInPlace();
}

void MusicSelectView::ShowRebuiltSongsInPlace()
{
    songList_.RebuildInPlace(SongListView::Unfocused::Position);
    RefreshSelectionPresentation();
    RefreshSearchPresentation();
}

void MusicSelectView::RefreshDifficulties()
{
    songList_.RefreshDifficulties();
    const auto *const pattern = selection_.SelectedPattern();
    if (parts_ && pattern != nullptr)
        parts_->information.RefreshDifficulty(*pattern);
}

void MusicSelectView::ShowRebuiltSongs()
{
    songList_.ResetScroll();
    RefreshCatalogPresentation();
}

void MusicSelectView::RefreshCatalogPresentation()
{
    RefreshSelection();
    RefreshCatalogParts();
}

void MusicSelectView::ShowReadSongs()
{
    songList_.RebuildInPlace(SongListView::Unfocused::FirstCard);
    RefreshSelectionPresentation();
    RefreshCatalogParts();
}

bool MusicSelectView::HoldsPress(const InputState &input) const noexcept
{
    const bool held = input.IsMouseButtonDown(MouseButton::Left) || input.WasMouseButtonReleased(MouseButton::Left);
    return held && inputRouter_.CapturedNode().has_value();
}

void MusicSelectView::RefreshCatalogParts()
{
    favoriteTabs_.Refresh(selection_.Favorites(), selection_.FavoriteFolder());
    RefreshSearchPresentation();
    if (parts_)
    {
        RefreshSongFolders();
        parts_->browser.ShowFilterActive(selection_.Filter().IsActive());
    }
}

bool MusicSelectView::ProcessFilterPanel(const InputState &input)
{
    if (!filterPanel_.IsVisible()) return false;
    for (const auto &action : canvas_->TakeActions()) filterPanel_.ProcessAction(action);
    filterPanel_.ProcessInput(input, keys_);
    if (auto applied = filterPanel_.TakeApplied())
    {
        selection_.SetFilter(std::move(*applied));
        ShowRebuiltSongs();
    }
    if (!filterPanel_.IsVisible()) inputRouter_.Reset(*canvas_);
    return true;
}

bool MusicSelectView::ProcessPlayOptionsPanel(const InputState &input)
{
    if (!playOptionsPanel_ || !playOptionsPanel_->IsVisible()) return false;
    for (const auto &action : canvas_->TakeActions()) playOptionsPanel_->ProcessAction(action);
    playOptionsPanel_->ProcessInput(input, keys_);
    // A failed Done points at the field to fix.
    if (const auto field = playOptionsPanel_->TakeFocusRequest())
        ui_modal::FocusField(keyboardRouter_, *canvas_, *field, textInput_.Get());
    if (auto applied = playOptionsPanel_->TakeApplied())
    {
        selection_.SetPlayOptions(std::move(*applied));
        records_.PlayOptionsChanged();
        RefreshPlayOptionsBadge();
    }
    if (auto options = playOptionsPanel_->TakeExport())
        command_ = SongSelectCommand::ExportAuto{std::move(*options)};
    if (playOptionsPanel_->TakeExportCancel())
        command_ = SongSelectCommand::CancelExport{};
    if (!playOptionsPanel_->IsVisible()) inputRouter_.Reset(*canvas_);
    return true; // Closing input and queued background actions never reach song selection.
}

bool MusicSelectView::ProcessDifficultyPanel(const InputState &input)
{
    if (!difficultyPanel_ || !difficultyPanel_->IsVisible())
        return false;
    for (const auto &action : canvas_->TakeActions())
        difficultyPanel_->ProcessAction(action);
    difficultyPanel_->ProcessInput(input, keys_);
    if (!difficultyPanel_->IsVisible())
        inputRouter_.Reset(*canvas_);
    return true;
}

void MusicSelectView::OpenDifficulty(SongDifficulties &difficulties)
{
    const auto *const pattern = selection_.SelectedPattern();
    if (!difficultyPanel_ || pattern == nullptr)
        return;
    auto key = DifficultyKeyOf(*pattern);
    const auto multiplier = difficulties.View().MultiplierFor(*pattern);
    if (!key || !multiplier)
        return;
    LeaveSearch();
    difficulties.Details().Show(pattern->patternPath, std::move(*key), *multiplier);
    difficultyFollowed_ = true;
    difficultyPanel_->Open(difficulties.View());
    difficultyPanel_->Follow(difficulties.Details());
    inputRouter_.Reset(*canvas_);
    HoldSearchFocus();
}

void MusicSelectView::FollowDifficulty(DifficultyDetails &details)
{
    if (!difficultyFollowed_)
        return;
    difficultyFollowed_ = difficultyPanel_ && difficultyPanel_->IsVisible();
    if (difficultyFollowed_)
        difficultyPanel_->Follow(details);
    else
        details.Close();
}

void MusicSelectView::ShowExport(const std::optional<double> progress)
{
    if (playOptionsPanel_)
        playOptionsPanel_->ShowExport(progress);
}

void MusicSelectView::RefreshSelection()
{
    songList_.Rebuild();
    RefreshSelectionPresentation();
    songList_.EnsureFocusedVisible();
}

void MusicSelectView::RefreshSelectionPresentation()
{
    if (!parts_)
        return;
    selection_.ClampSelection();
    const auto *const song = selection_.FocusedSong();
    const auto *const pattern = song != nullptr ? selection_.SelectedPattern() : nullptr;
    const auto viewport = parts_->board.Node().NodeSize();
    // The picture is read for the window from its first request, also before the first layout and on re-entry.
    artwork_.SetScreen(ScreenFit());
    // Song select shows the chart BG centred; its authored offset is for the loading, play and result screens.
    artwork_.SetImage(pattern != nullptr ? pattern->backgroundPath : std::nullopt, viewport);
    parts_->information.Show(song, selection_.FocusedTexts(), pattern, selection_.Notation());
    parts_->footer.ShowError(LaunchErrorText(selection_, MusicSelect(*texts_)));
    parts_->footer.SetGoEnabled(pattern != nullptr);
    parts_->footer.SetDifficultyEnabled(pattern != nullptr && DifficultyKeyOf(*pattern).has_value());
}

void MusicSelectView::RefreshPlayOptionsBadge()
{
    if (parts_)
        parts_->footer.ShowChangedOptions(
            ChangedPlayOptionCount(PlayOptionsIn(selection_.Mode(), selection_.CurrentPlayOptions()),
                                   ModeOptionDefinitions(selection_.Mode())));
}

void MusicSelectView::RefreshSearchPresentation()
{
    if (parts_)
        parts_->browser.Search().Show(selection_.SearchText(), selection_.VisibleSongs().size());
}

void MusicSelectView::ApplyTexts()
{
    parts_->footer.RefreshTexts();
    parts_->information.RefreshTexts();
    parts_->browser.RefreshTexts();
    if (parts_->importButton)
        parts_->importButton->RefreshTexts();
    const auto hint = [this](const Visual2DNode *node, const char *key) {
        if (node != nullptr)
            tooltip_->Set(*node, {std::wstring(texts_->Get(key))});
    };
    hint(records_.QueryButton(), "Tooltips.filterRecords");
    hint(favoriteTabs_.ManageButton(), "Tooltips.favoriteFolders");
    records_.RefreshTexts();
    options_->RefreshTexts();
    if (playOptionsPanel_)
        playOptionsPanel_->RefreshTexts();
    if (difficultyPanel_)
        difficultyPanel_->RefreshTexts();
    filterPanel_.RefreshTexts();
    const auto window = window_.Size();
    records_.SetViewport(window.height);
    filterPanel_.SetViewport(window.width, window.height);
    RefreshSongFolders();
    favoriteTabs_.Refresh(selection_.Favorites(), selection_.FavoriteFolder());
    favoritesPanel_.RefreshTexts();
    osuImportPanel_.RefreshTexts();
    RefreshPlayOptionsBadge();
    RefreshSelectionPresentation();
    RefreshSearchPresentation();
    textRevision_ = texts_->Revision();
}

void MusicSelectView::RefreshSongFolders()
{
    const auto &folders = settings_->Values().songFolders;
    const auto places = settings_->SongPlaces();
    const auto &missing = selection_.Catalog().missingRoots;
    options_->ShowMissingSongsFolders(missing);
    std::vector<std::wstring> names{std::wstring(texts_->Get("Favorites.all"))};
    for (const auto &folder : folders.All())
    {
        const bool away = std::ranges::find(missing, places.Resolve(folder.path)) != missing.end();
        names.push_back(away ? std::vformat(texts_->Get("MusicSelect.songFolderMissing"), std::make_wformat_args(folder.name))
                             : folder.name);
    }
    const auto shown = folders.Shown(features_.folders);
    parts_->browser.ShowSongFolders(std::move(names), shown ? *shown + 1 : 0);
    settingsRevision_ = settings_->Revision();
}

void MusicSelectView::ShowImportFolder()
{
    const auto &folders = settings_->Values().songFolders;
    const auto shown = folders.Shown(features_.folders);
    if (shown && *shown != folders.ImportIndex())
        ShowSongFolder(folders.ImportIndex() + 1);
}

void MusicSelectView::ShowSongFolder(const std::size_t item)
{
    auto values = settings_->Values();
    values.songFolders.Show(features_.folders, item == 0 ? std::nullopt : std::optional{item - 1});
    // The other values are in use already, so nothing of it can be refused.
    if (const auto refused = settings_->Save(values))
        return selection_.SetLaunchError(SongSelectionState::LaunchErrorKind::Catalog, *refused);
    selection_.ShowSongFolder(settings_->ShownSongsRoot(features_.folders));
    ShowRebuiltSongs();
    songList_.EnsureFocusedVisible();
}

void MusicSelectView::FollowTextsAndNotation()
{
    if (settingsRevision_ != settings_->Revision())
        RefreshSongFolders();
    // The notation option changes the shown texts and the name/artist order.
    if (selection_.Notation() != settings_->Values().notation)
    {
        selection_.SetNotation(settings_->Values().notation);
        ShowRebuiltSongs();
        songList_.EnsureFocusedVisible();
    }
    if (textRevision_ != texts_->Revision())
    {
        ApplyTexts();
        songList_.Rebuild();
    }
}

ImageFit MusicSelectView::ScreenFit() const
{
    return ScreenImageFit(canvas_->ViewportSize());
}

void MusicSelectView::UpdateResponsiveLayout()
{
    const Size canvasSize = canvas_->LogicalSize();
    const SongSelectFrame frame = CalculateFrame(canvasSize.width);
    const float height = layout::CanvasSize.height;
    parts_->board.Layout(canvasSize, frame);
    artwork_.SetScreen(ScreenFit());
    artwork_.LayoutBackground({frame.width, height});
    records_.SetBounds(TopLeft(frame.record, height));
    parts_->information.SetBounds(TopLeft(frame.detail, height));
    parts_->browser.SetBounds(TopLeft(frame.list, height));
    favoriteTabs_.SetBounds(TopLeft(layout::Tabs, parts_->browser.Node().NodeSize().height));
    songList_.SetLayout();
    parts_->footer.Layout(frame);
    const auto window = window_.Size();
    filterPanel_.SetViewport(window.width, window.height);
    if (playOptionsPanel_)
        playOptionsPanel_->SetViewport(window.height);
    if (difficultyPanel_)
        difficultyPanel_->Layout();
    records_.SetViewport(window.height);
    favoritesPanel_.SetViewport();
    osuImportPanel_.SetViewport();
}

void MusicSelectView::OpenOsuImportPanel(std::wstring folder, std::vector<OsuImportDifficulty> difficulties)
{
    LeaveSearch();
    osuImportPanel_.Open(std::move(folder), std::move(difficulties));
    inputRouter_.Reset(*canvas_);
    HoldSearchFocus();
}

void MusicSelectView::ShowOsuProgress(const std::wstring &folder, const OsuImportProgress &progress)
{
    const bool opening = !osuImportPanel_.ShowsProgress();
    osuImportPanel_.ShowProgress(folder, progress);
    if (!opening)
        return;
    LeaveSearch();
    inputRouter_.Reset(*canvas_);
    HoldSearchFocus();
}

bool MusicSelectView::ProcessOsuImportPanel(const InputState &input)
{
    if (!osuImportPanel_.IsVisible())
        return false;
    for (const auto &action : canvas_->TakeActions())
        if (osuImportPanel_.ProcessAction(action))
            inputRouter_.Reset(*canvas_);
    osuImportPanel_.ProcessInput(input, canvasPointer_);
    if (!osuImportPanel_.IsVisible())
        inputRouter_.Reset(*canvas_);
    return true;
}

void MusicSelectView::SelectSearch()
{
    HoldSearchFocus();
    parts_->browser.Search().Input().SelectAll();
}

void MusicSelectView::ClearSearch()
{
    parts_->browser.Search().Clear();
    SynchronizeSearchText();
}

void MusicSelectView::LeaveSearch()
{
    if (keyboardRouter_.FocusedNode() == parts_->browser.Search().InputId())
        keyboardRouter_.Blur();
    SynchronizeSearchText();
    RefreshSearchPresentation();
}

void MusicSelectView::SynchronizeSearchText()
{
    auto text = parts_->browser.Search().TakeText();
    if (!text || *text == selection_.SearchText())
        return;
    selection_.SetSearchText(std::move(*text));
    ShowRebuiltSongs();
}

void MusicSelectView::HoldSearchFocus()
{
    if (!parts_)
        return;
    const NodeId search = parts_->browser.Search().InputId();
    const bool window = IsSelectionModalVisible() || alert_->IsOpen();
    const bool covered = window || options_->IsOpen() || songMenu_.IsOpen();
    if (covered || !visible_)
    {
        if (keyboardRouter_.FocusedNode() == search)
            LeaveSearch();
        return;
    }
    // An open drop-down list confines the keyboard to itself, so Focus refuses the box while one is open.
    if (!keyboardRouter_.HasFocus())
        static_cast<void>(keyboardRouter_.Focus(*canvas_, search, textInput_.Get()));
}

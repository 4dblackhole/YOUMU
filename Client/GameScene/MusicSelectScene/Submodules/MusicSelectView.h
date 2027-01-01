#pragma once
#include "PhantomCore.h"
#include "Presentation/LiveWindow.h"
#include "Presentation/OptionsPanel.h"
#include "Presentation/UiAlert.h"
#include "Presentation/UiKit.h"
#include "Presentation/PlayOptionsPanel.h"
#include "Presentation/SeenRevisions.h"
#include "SongSelectionState.h"
#include "DifficultyPanel.h"
#include "SongFilterPanel.h"
#include "SongRecordView.h"
#include "SongFavoriteTabs.h"
#include "SongFavoritesPanel.h"
#include "OsuImportPanel.h"
#include "SongSelectCommand.h"
#include "SongSelectRole.h"
#include "SongBackgroundPreview.h"
#include "SongListView.h"
#include "SongContextMenu.h"
#include "SongDeletionPrompt.h"
#include "SongSelectLayout.h"
#include "SongSelectBoard.h"
#include "SongInformationPanel.h"
#include "SongBrowserPanel.h"
#include "SongSelectFooter.h"
#include "OsuImportButton.h"
#include "Texts/TextCatalog.h"
#include <filesystem>
#include <optional>
#include <vector>

// Song select's coordinator: its parts each own their nodes and report what the user did (a search typed, a sort
// chosen, GO pressed), and only this class changes the selection and then shows the result in every part.
class MusicSelectView final
{
  public:
    // skin, theme: the game client's, which outlive every Scene; the options panel changes the skin.
    // features: the parts of this song select (ISongSelectRole). recordDatabase: the play record file the record list reads (GameDataPaths.h in the game).
    MusicSelectView(PhantomCore::ScreenVisual2DManager &visuals, SongSelectionState &state,
                    const SongSelectFeatures &features, TextCatalog &texts,
                    OptionSettings &options, SkinSetSelection &skin, const UiTheme &theme,
                    std::filesystem::path recordDatabase)
        : selection_(state), features_(features), screenVisuals_(visuals), texts_(texts),
          settings_(options), skin_(skin), theme_(theme), filterPanel_(theme),
          records_(texts, visuals, skin, theme, std::move(recordDatabase)),
          favoriteTabs_(skin, theme), osuImportPanel_(theme), deletionPrompt_(texts),
          artwork_(visuals, skin), songList_(visuals, skin, theme, state, texts, features.chartAdding)
    {
    }
    // A view whose Initialize failed has no Shutdown call: its panels still go before the Canvas.
    ~MusicSelectView()
    {
        if (canvas_ != nullptr)
            Shutdown();
    }
    MusicSelectView(const MusicSelectView &) = delete;
    MusicSelectView &operator=(const MusicSelectView &) = delete;
    void SetVisible(bool visible);
    void Initialize(const PhantomCore::EngineServices &services);
    // What this frame asks the scene to do, or nothing.
    [[nodiscard]] std::optional<SongSelectCommand::Any> Update(const PhantomCore::InputState &rawInput,
                                                               double deltaSeconds);
    void OnResize(const std::uint32_t width, const std::uint32_t height);
    void Shutdown() noexcept;
    void RebuildVisibleSongs();
    // Lists the songs again after their difficulties changed their order by themselves: the focused song's card stays
    // where it is on the screen.
    void RelistInPlace();
    void RefreshDifficulties();
    void RefreshCatalogPresentation();
    // Shows what a scan read since the last time. The list stays where the player looks: the songs come in around the
    // focused card, or around the first card shown when the focused one is scrolled away.
    void ShowReadSongs();
    // Whether a press on this screen is still down or ends in this Update. New songs wait for its end: their cards
    // would replace the pressed one, and its click would be lost.
    [[nodiscard]] bool HoldsPress(const PhantomCore::InputState &input) const noexcept;
    // Shows the folder new songs go to, unless every folder is shown.
    void ShowImportFolder();
    void RefreshSelectionPresentation();
    // Back from a play: the record list opens the page of the record this save stores (SongRecordView::OpenPageOf).
    void ShowSavedRecord(std::shared_ptr<const RecordSave> save) { records_.OpenPageOf(std::move(save)); }
    // Opens the shared alert above song select. Panels with text boxes close first, and until the
    // alert is answered no key or pointer reaches song select.
    void ShowAlert(AlertContent content);
    // Editor song select: lists the difficulties of a scanned osu! song folder. The answer
    // (Import with the checked ones, or Cancel) is taken once with TakeOsuImportChoice.
    void OpenOsuImportPanel(std::wstring folder, std::vector<OsuImportDifficulty> difficulties);
    [[nodiscard]] std::optional<OsuImportChoice> TakeOsuImportChoice() { return osuImportPanel_.TakeChoice(); }
    // The running conversion or placement in the same panel (bar, count, current file, Cancel).
    void ShowOsuProgress(const std::wstring &folder, const OsuImportProgress &progress);
    void HideOsuProgress() noexcept { osuImportPanel_.HideProgress(); }
    [[nodiscard]] bool TakeOsuCancel() noexcept { return osuImportPanel_.TakeCancel(); }
    // Collection import/export asks this for files; tests answer without the Windows dialog.
    void SetCollectionFilePicker(CollectionFilePicker picker);
    // The scene reports whether the focused song is the one being heard.
    void SetNowPlaying(const bool playing) { songList_.SetNowPlaying(playing); }
    // How far the MP4 of an auto play is (0..1), shown in Play options; its button without one.
    void ShowExport(std::optional<double> progress);
    // The difficulty panel for the selected chart, with the view the list shows; nothing for a chart without a difficulty.
    void OpenDifficulty(SongDifficulties &difficulties);
    // Each frame: the panel shows what details has of its chart, and closing it closes them.
    void FollowDifficulty(DifficultyDetails &details);
    // Whether a panel that changes what a play starts with is open: the options drawer or Play options.
    [[nodiscard]] bool OptionsOpen() const noexcept
    {
        const bool drawer = options_.has_value() && options_->IsOpen();
        return drawer || (playOptionsPanel_.has_value() && playOptionsPanel_->IsVisible());
    }

  private:
    // Shows the songs the selection lists anew, from the top.
    void ShowRebuiltSongs();
    // The same without scrolling: the focused song's card stays where it is on the screen.
    void ShowRebuiltSongsInPlace();
    // What the catalog changes beside the song list: the collection tabs, the search box, the folders and the filter.
    void RefreshCatalogParts();
    using SortMode = SongSelectionState::SortMode;

    void UpdateRecords();
    void OpenRecordFilter();
    bool ProcessRecordFilterPanel(const PhantomCore::InputState &input);
    bool ProcessPlayOptionsPanel(const PhantomCore::InputState &input);
    bool ProcessDifficultyPanel(const PhantomCore::InputState &input);
    void ApplyTexts();
    // Shows a new notation or language (TextCatalog::Revision) once it is chosen; nothing while both stay.
    void FollowTextsAndNotation();
    // The folder drop-down as the options and the last scan have it (a folder that is away says so), and a choice in it.
    void RefreshSongFolders();
    void ShowSongFolder(std::size_t item);
    void RefreshPlayOptionsBadge();
    void UpdateResponsiveLayout();
    // The screen pixels of the Canvas, which follows the window even while another Scene is shown (BeginScene
    // comes before OnResize on re-entry).
    [[nodiscard]] PhantomCore::ImageFit ScreenFit() const;
    void RefreshSearchPresentation();
    [[nodiscard]] PhantomCore::PointerInput CanvasPointerInput(const PhantomCore::InputState &input);
    // Looks again for what is under a still pointer when a panel changed (its Revision) or, while one is open, the
    // player did something.
    void FollowPanels(const PhantomCore::InputState &input);
    void ProcessPointer(const PhantomCore::InputState &input, double deltaSeconds);
    bool ProcessAlert(const PhantomCore::InputState &input);
    bool ProcessActions();
    // One Canvas action: the answer ProcessActions returns, or empty when no control here took it. The groups
    // are tried in this order: Options and Play options, the song browser's tabs, buttons and selectors (only
    // while Options is closed), then for clicks the records, footer and search field, and the song list.
    [[nodiscard]] std::optional<bool> ProcessAction(const PhantomCore::Action &action);
    // The footer's options and play options buttons (the drawer's own actions go to ApplyOptionsAction first).
    [[nodiscard]] std::optional<bool> ProcessOptionsAction(const PhantomCore::Action &action);
    // An action of the options drawer's controls, applied with the texts and list it changes (FollowTextsAndNotation);
    // false for another.
    bool ApplyOptionsAction(const PhantomCore::Action &action);
    [[nodiscard]] std::optional<bool> ProcessBrowserAction(const PhantomCore::Action &action);
    [[nodiscard]] std::optional<bool> ProcessFooterAction(const PhantomCore::Action &action);
    [[nodiscard]] std::optional<bool> ProcessListAction(const PhantomCore::Action &action);
    // What a click in the song list or the record column does; the answer is ProcessAction's.
    [[nodiscard]] bool OnListClick(const SongListView::CreateDifficultyClicked &click);
    [[nodiscard]] bool OnListClick(const SongListView::SongClicked &click);
    [[nodiscard]] bool OnListClick(const SongListView::PatternClicked &click);
    [[nodiscard]] bool OnRecordClick(const SongRecordView::FilterClicked &click);
    [[nodiscard]] bool OnRecordClick(const SongRecordView::PageTurned &click);
    [[nodiscard]] bool OnRecordClick(SongRecordView::RecordClicked &click);
    bool ProcessFilterPanel(const PhantomCore::InputState &input);
    bool ProcessFavoritesPanel(const PhantomCore::InputState &input);
    void OpenFavoritesPanel();
    bool ProcessOsuImportPanel(const PhantomCore::InputState &input);
    // The right-click menu of song cards and difficulty rows (SongSelectMenu.cpp).
    bool ProcessSongMenu(const PhantomCore::InputState &input);
    // Runs the song menu's chosen item; false for an action that is not the menu's choice.
    bool ProcessSongMenuAction(const PhantomCore::Action &action);
    void OpenSongMenu(const SongListView::ContextTarget &target);
    // What changes a song's files: only for the game's own.
    void AddOwnSongEntries(bool onDifficulty);
    // One item of the open menu and what choosing it does.
    struct SongMenuEntry
    {
        SongContextMenu::Item item;
        void (MusicSelectView::*run)();
    };
    void AskForNewDifficulty() { command_ = SongSelectCommand::CreateDifficulty{}; }
    void AskToEdit() { command_ = SongSelectCommand::EditPattern{}; }
    void AskToImportDifficulty();
    void AskToImportSong(); // Every chart of it.
    void AskToOpenFolder();
    void AskToDeleteDifficulty();
    void AskToDeleteSong();
    void AskToDelete(const SongCatalogEntry &song, std::optional<std::size_t> pattern);
    // A right-click on a record row asks at once whether to delete that record (SongSelectMenu.cpp).
    void AskToDeleteRecord(const PlayRecord &record);
    void AnswerDeletion(std::optional<std::size_t> chosen);
    // Closes every panel, menu and list over the screen without applying it.
    void CloseCovers();
    // Closes what an alert may not stand over, then opens it.
    void OpenAlert(AlertContent content);
    [[nodiscard]] bool IsSelectionModalVisible() const noexcept
    {
        const bool listPanel = favoritesPanel_.IsVisible() || osuImportPanel_.IsVisible();
        const bool filterOrRecords = filterPanel_.IsVisible() || records_.FilterVisible();
        const bool playOptions = playOptionsPanel_ && playOptionsPanel_->IsVisible();
        const bool chartPanel = playOptions || (difficultyPanel_ && difficultyPanel_->IsVisible());
        return listPanel || filterOrRecords || chartPanel;
    }
    bool ProcessKeyboard(const PhantomCore::InputState &input);
    // The footer button and F1 open Play options with the current selection's options.
    void OpenPlayOptions();
    // Ctrl+F: the whole search selected, so that typing replaces it.
    void SelectSearch();
    void ClearSearch();
    // Commits what the search box composes and takes the keyboard from it, before something covers the screen.
    void LeaveSearch();
    void SynchronizeSearchText();
    // The search box has the keyboard whenever the screen is in front, and not while anything covers it.
    void HoldSearchFocus();
    void MoveSongFocus(const int delta);
    void MoveDifficultyFocus(const int delta);
    void SelectVisibleSong(const std::size_t visiblePosition);
    void SelectPattern(const std::size_t index);
    void RefreshSelection();
    // The Scene's song library owns it and outlives this view (MusicSelectScene declares it before view_).
    SongSelectionState &selection_; // style-allow(reference-member): ClientLogic: no engine dependency
    const SongSelectFeatures features_;
    std::optional<SongSelectCommand::Any> command_;
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> screenVisuals_;
    // Borrowed from YOUMUGame through the Scene; YOUMUGame outlives its Scenes (the engine's Shutdown destroys
    // them before it).
    PhantomCore::Borrowed<TextCatalog> texts_;
    PhantomCore::Borrowed<OptionSettings> settings_;
    // The game client's; it outlives the view (see the constructor). Options changes it.
    PhantomCore::Borrowed<SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiTheme> theme_;         // The same.
    SongFilterPanel filterPanel_;
    // Borrows tooltip_ (SetTooltip) while the screen is initialized; its Shutdown lets it go.
    SongRecordView records_;
    SongFavoriteTabs favoriteTabs_;
    SongFavoritesPanel favoritesPanel_;
    OsuImportPanel osuImportPanel_;
    SongContextMenu songMenu_;
    std::vector<SongMenuEntry> songMenuEntries_; // The open menu's, in its order.
    SongDeletionPrompt deletionPrompt_;
    SongBackgroundPreview artwork_;
    // Borrows tooltip_, inputRouter_ and canvas_ (Attach), declared after it and so destroyed first; its Shutdown
    // lets the tooltip and router go and forgets the Canvas.
    SongListView songList_;
    std::uint64_t textRevision_{};
    LiveWindow window_;
    bool visible_{true};
    PhantomCore::ScreenCanvasHandle canvasHandle_;
    // canvasHandle_ owns the Canvas and every node of this view and its panels; Shutdown forgets them before
    // releasing it.
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Visual2DInputRouter inputRouter_;
    // The panels as FollowPanels last saw them, and whether they changed or had input then.
    SeenRevisions<5> seenPanels_;
    bool panelsStirred_{};
    // The search field's keyboard focus. Shutdown resets it before the Canvas goes.
    PhantomCore::Visual2DKeyboardRouter keyboardRouter_;
    // EngineServices::textInput (null without a window), which outlives the view.
    PhantomCore::Borrowed<PhantomCore::ITextInputHost> textInput_;
    // Which keys a focused field took in this Update (KeyboardResult::Captures); the screen's shortcuts wait for them.
    PhantomCore::KeyboardResult keys_{};
    std::optional<PhantomCore::Point> canvasPointer_;
    // The fixed parts of the screen.
    struct Parts
    {
        Parts(PhantomCore::Visual2DCanvas &canvas, const SongSelectUi &ui, SongBackgroundPreview &artwork,
              const SongSelectionState &selection, const SongSelectFeatures &features);
        SongSelectBoard board;
        SongInformationPanel information;
        SongBrowserPanel browser;
        SongSelectFooter footer;
        std::optional<OsuImportButton> importButton; // Only the editor's song select imports.
    };
    // Popups and parts on the Canvas, from Initialize until Shutdown; declared after it and so destroyed first. A part
    // leases the images its nodes draw; Shutdown ends the parts right before the Canvas, with no frame between.
    std::optional<PhantomCore::Tooltip> tooltip_;
    std::optional<Parts> parts_;
    std::optional<OptionsPanel> options_;
    std::optional<PlayOptionsPanel> playOptionsPanel_; // Only where songs are played.
    std::optional<DifficultyPanel> difficultyPanel_;   // The same.
    bool difficultyFollowed_{}; // The details hold the panel's chart.
    std::uint64_t settingsRevision_{}; // Of the options the folder drop-down shows.
    std::optional<UiAlert> alert_;
};

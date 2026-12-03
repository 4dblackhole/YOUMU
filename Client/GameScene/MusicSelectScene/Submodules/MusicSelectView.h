#pragma once
#include "PhantomCore.h"
#include "Presentation/OptionsPanel.h"
#include "Presentation/UiAlert.h"
#include "Presentation/UiDropdown.h"
#include "Presentation/UiTooltip.h"
#include "Presentation/PlayOptionsPanel.h"
#include "SongSelectionState.h"
#include "SongFilterPanel.h"
#include "SongRecordView.h"
#include "SongFavoriteTabs.h"
#include "SongFavoritesPanel.h"
#include "OsuImportPanel.h"
#include "SongSelectPurpose.h"
#include "SongBackgroundPreview.h"
#include "SongListView.h"
#include "SongContextMenu.h"
#include "GameFlow/SongDeletion.h"
#include "SongSelectLayout.h"
#include "Texts/TextCatalog.h"
#include <filesystem>
#include <array>
#include <vector>

enum class SongSelectCommand
{
    None,
    Back,
    Launch,
    CreateDifficulty,
    ConvertOsu,
    OpenRecord, // A record row was clicked; TakeOpenedRecord gives it.
    EditPattern, // Right-click menu: open the selected difficulty in the editor.
    DeleteFiles, // The delete was confirmed; TakeApprovedDeletion gives what to recycle.
    OpenFolder   // Right-click menu: TakeFolderToOpen gives the song folder.
};
class MusicSelectView final
{
  public:
    // skin, fonts: the game client's, which outlive every Scene; the options panel changes the skin.
    // recordDatabase: the play record file the record list reads (GameDataPaths.h in the game).
    MusicSelectView(PhantomCore::ScreenVisual2DManager &visuals, SongSelectionState &state,
                    SongSelectPurpose purpose, TextCatalog &texts,
                    OptionSettings &options, SkinSetSelection &skin, const UiFonts &fonts,
                    std::filesystem::path recordDatabase)
        : selection_(state), purpose_(purpose), screenVisuals_(visuals), texts_(texts),
          settings_(options), skin_(skin), fonts_(fonts), options_(texts, options, skin, fonts, &visuals),
          playOptionsPanel_(fonts), filterPanel_(fonts), records_(texts, visuals, skin, fonts, std::move(recordDatabase)),
          favoriteTabs_(skin, fonts), osuImportPanel_(fonts), tooltip_(fonts), alert_(skin, fonts),
          artwork_(visuals, skin), songList_(visuals, skin, fonts, state, texts, purpose == SongSelectPurpose::Editor)
    {
    }
    void SetVisible(bool visible)
    {
        visible_ = visible;
        if (!visible) { filterPanel_.Close(); favoritesPanel_.Close(); osuImportPanel_.Close(); records_.CloseFilter(); playOptionsPanel_.Dismiss(); tooltip_.Hide(); alert_.Hide(); songMenu_.Close(); pendingDeletion_.reset(); pendingRecordDeletion_.reset(); if (canvas_) CollapseDropdowns(*canvas_); }
        else records_.Invalidate();
        static_cast<void>(canvasHandle_.SetVisible(visible));
        UpdateSearchInputVisibility();
    }
    void Initialize(const PhantomCore::EngineServices &services);
    SongSelectCommand Update(const PhantomCore::InputState &input, double deltaSeconds);
    void OnResize(const std::uint32_t width, const std::uint32_t height);
    void Shutdown() noexcept;
    void RebuildVisibleSongs();
    void RefreshCatalogPresentation();
    void RefreshSelectionPresentation();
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
    // The record whose row was clicked (SongSelectCommand::OpenRecord), taken once.
    [[nodiscard]] std::optional<PlayRecord> TakeOpenedRecord() noexcept { return records_.TakeOpenedRecord(); }
    // Collection import/export asks this for files; tests answer without the Windows dialog.
    void SetCollectionFilePicker(CollectionFilePicker picker);
    // What the confirmed delete sends to the Recycle Bin (SongSelectCommand::DeleteFiles), taken once.
    [[nodiscard]] std::optional<SongDeletion> TakeApprovedDeletion() noexcept { return std::exchange(approvedDeletion_, std::nullopt); }
    // The song folder Open folder asks for (SongSelectCommand::OpenFolder), taken once.
    [[nodiscard]] std::optional<std::filesystem::path> TakeFolderToOpen() noexcept { return std::exchange(folderToOpen_, std::nullopt); }
    // The scene reports whether the focused song is the one being heard.
    void SetNowPlaying(const bool playing) { songList_.SetNowPlaying(playing); }

  private:
    // Shows the songs the selection lists anew, from the top.
    void ShowRebuiltSongs();
    using SortMode = SongSelectionState::SortMode;

    void CreateSheet();
    void CreateLetterbox();
    void CreateRecordPanel();
    void UpdateRecords();
    void OpenRecordFilter();
    bool ProcessRecordFilterPanel(const PhantomCore::InputState &input);
    bool ProcessPlayOptionsPanel(const PhantomCore::InputState &input);
    void CreateSongInformationPanel();
    void CreateSongBrowser();
    void CreateFooter();
    // Editor song select: Import from osu! at the top of the left column (where game song select has records).
    void CreateImportButton();
    void ApplyTexts();
    void ApplyTooltips();
    void RefreshPlayOptionsBadge();
    void UpdateResponsiveLayout();
    void UpdateRecordPanelLayout();
    void UpdateSongInformationLayout();
    void UpdateSongBrowserLayout();
    void UpdateFooterLayout(const song_select::SongSelectFrame &frame);
    void UpdateLetterbox(PhantomCore::Size canvasSize, const song_select::SongSelectFrame &frame);
    void UpdateSheetLayout(const song_select::SongSelectFrame &frame);
    void RefreshSearchPresentation();
    // The parts of RefreshSelectionPresentation (SongSelectPanels.cpp): the Go error bubble, the song half and
    // the chart half of the details, and the stat cells.
    void PresentLaunchError();
    void ClearSongPresentation();
    void ClearPatternPresentation();
    void PresentSong(const SongCatalogEntry &song);
    void PresentPattern(const SongCatalogPattern &selected);
    void PresentStats(const SongCatalogPattern &selected);
    [[nodiscard]] PhantomCore::PointerInput CanvasPointerInput(const PhantomCore::InputState &input);
    void ProcessPointer(const PhantomCore::InputState &input);
    bool ProcessAlert(const PhantomCore::InputState &input);
    bool ProcessActions();
    // One Canvas action: the answer ProcessActions returns, or empty when no control here took it. The groups
    // are tried in this order: Options and Play options, the song browser's tabs, buttons and selectors (only
    // while Options is closed), then for clicks the records, footer and search field, and the song list.
    [[nodiscard]] std::optional<bool> ProcessAction(const PhantomCore::Action &action);
    [[nodiscard]] std::optional<bool> ProcessOptionsAction(const PhantomCore::Action &action);
    [[nodiscard]] std::optional<bool> ProcessBrowserAction(const PhantomCore::Action &action);
    [[nodiscard]] std::optional<bool> ProcessFooterAction(const PhantomCore::Action &action);
    [[nodiscard]] std::optional<bool> ProcessListAction(const PhantomCore::Action &action);
    bool ProcessFilterPanel(const PhantomCore::InputState &input);
    bool ProcessFavoritesPanel(const PhantomCore::InputState &input);
    void OpenFavoritesPanel();
    bool ProcessOsuImportPanel(const PhantomCore::InputState &input);
    // The right-click menu of song cards and difficulty rows (SongSelectMenu.cpp).
    bool ProcessSongMenu(const PhantomCore::InputState &input);
    void OpenSongMenu(const SongListView::ContextTarget &target);
    void RunSongMenuItem(SongMenuItem item);
    void AskToDelete(const SongCatalogEntry &song, std::optional<std::size_t> pattern);
    // A right-click on a record row asks at once whether to delete that record (SongSelectMenu.cpp).
    void AskToDeleteRecord(const PlayRecord &record);
    void AnswerDeletion(std::optional<std::size_t> chosen);
    [[nodiscard]] bool IsSelectionModalVisible() const noexcept
    {
        const bool listPanel = favoritesPanel_.IsVisible() || osuImportPanel_.IsVisible();
        const bool filterOrRecords = filterPanel_.IsVisible() || records_.FilterVisible();
        return listPanel || filterOrRecords || playOptionsPanel_.IsVisible();
    }
    void RefreshFilterButton();
    bool ProcessKeyboard(const PhantomCore::InputState &input);
    // The footer button and F1 open Play options with the current selection's options.
    void OpenPlayOptions();
    bool ProcessSearchKeyboard(const PhantomCore::InputState &input);
    void SetSearchFocus(bool focused, bool selectAll = false);
    void SynchronizeSearchText();
    void UpdateSearchInputLayout();
    void UpdateSearchInputVisibility();
    void MoveSongFocus(const int delta);
    void MoveDifficultyFocus(const int delta);
    void SelectVisibleSong(const std::size_t visiblePosition);
    void SelectPattern(const std::size_t index);
    bool IsEditorSongSelect() const noexcept;
    void RefreshSelection();
    // The Scene's song library owns it and outlives this view (MusicSelectScene declares it before view_).
    SongSelectionState &selection_;
    const SongSelectPurpose purpose_;
    SongSelectCommand command_{};
    PhantomCore::ScreenVisual2DManager &screenVisuals_;
    // Borrowed from YOUMUGame through the Scene; YOUMUGame outlives its Scenes (the engine's Shutdown destroys
    // them before it).
    TextCatalog &texts_;
    OptionSettings &settings_;
    const SkinSetSelection &skin_; // The game client's; it outlives the view (see the constructor).
    const UiFonts &fonts_;         // The same.
    OptionsPanel options_;
    PlayOptionsPanel playOptionsPanel_;
    SongFilterPanel filterPanel_;
    // Borrows tooltip_ (SetTooltip), declared after it and so destroyed first; it has no destructor that uses it.
    SongRecordView records_;
    SongFavoriteTabs favoriteTabs_;
    SongFavoritesPanel favoritesPanel_;
    OsuImportPanel osuImportPanel_;
    UiTooltip tooltip_;
    UiAlert alert_;
    SongContextMenu songMenu_;
    // The delete the shown confirmation asks about, and the one the user confirmed.
    std::optional<SongDeletion> pendingDeletion_, approvedDeletion_;
    // The record the shown confirmation asks about.
    std::optional<std::int64_t> pendingRecordDeletion_;
    std::optional<std::filesystem::path> folderToOpen_;
    SongBackgroundPreview artwork_;
    // Borrows tooltip_, inputRouter_ and canvas_ (Attach), declared after it and so destroyed first; it has no
    // destructor that uses them, and Shutdown forgets the router and Canvas.
    SongListView songList_;
    std::uint64_t textRevision_{};
    std::uint32_t width_{1280};
    std::uint32_t height_{720};
    bool searchFocused_{};
    bool visible_{true};
    std::unique_ptr<PhantomCore::ITextInput> searchInput_;
    PhantomCore::Visual2DNode *importButton_{}, *importLabel_{}, *importHelp_{};
    PhantomCore::ScreenCanvasHandle canvasHandle_;
    // canvasHandle_ owns the Canvas and every node of this view and its panels; Shutdown forgets them before
    // releasing it.
    PhantomCore::Visual2DCanvas *canvas_{};
    PhantomCore::Visual2DInputRouter inputRouter_;
    std::optional<PhantomCore::Point> canvasPointer_;
    PhantomCore::Visual2DNode *board_{};
    PhantomCore::Visual2DNode *background_{};
    PhantomCore::Visual2DNode *sheetEdge_{};
    PhantomCore::Visual2DNode *sheet_{};
    PhantomCore::Visual2DNode *sheetExtension_{};
    PhantomCore::Visual2DNode *columnRule_{};
    PhantomCore::Visual2DNode *footerBar_{};
    std::array<PhantomCore::Visual2DNode *, 4> letterbox_{};
    PhantomCore::Visual2DNode *recordPanel_{};
    PhantomCore::Visual2DNode *informationPanel_{};
    PhantomCore::Visual2DNode *difficultyBlock_{};
    PhantomCore::Visual2DNode *levelBadge_{};
    PhantomCore::Visual2DNode *creatorIcon_{}, *artistIcon_{};
    // Table rules: top, bottom, between the rows, then between the columns.
    std::array<PhantomCore::Visual2DNode *, 5> statRules_{};
    std::array<PhantomCore::Visual2DNode *, 6> statCaptions_{};
    std::array<PhantomCore::Visual2DNode *, 6> statValues_{};
    PhantomCore::Visual2DNode *browserPanel_{};
    PhantomCore::Visual2DNode *searchField_{};
    PhantomCore::Visual2DNode *searchCountLabel_{};
    PhantomCore::Visual2DNode *sortSelector_{};
    PhantomCore::Visual2DNode *filterButton_{};
    PhantomCore::Visual2DNode *selectedSongLabel_{};
    PhantomCore::Visual2DNode *selectedArtistLabel_{};
    PhantomCore::Visual2DNode *selectedPatternLabel_{};
    PhantomCore::Visual2DNode *selectedCreatorLabel_{};
    PhantomCore::Visual2DNode *modeSelector_{};
    PhantomCore::NodeId modeSelectorId_{};
    PhantomCore::Visual2DNode *playOptionsButton_{};
    PhantomCore::NodeId playOptionsButtonId_{};
    PhantomCore::Visual2DNode *playOptionsBadge_{}, *playOptionsBadgeText_{};
    PhantomCore::Visual2DNode *optionButton_{};
    PhantomCore::Visual2DNode *backButton_{};
    PhantomCore::Visual2DNode *backLabel_{};
    PhantomCore::Visual2DNode *goButton_{};
    PhantomCore::Visual2DNode *goLabel_{};
    PhantomCore::Visual2DNode *goError_{};
    PhantomCore::Visual2DNode *goErrorLabel_{};
    PhantomCore::NodeId sortSelectorId_{};
    PhantomCore::NodeId searchFieldId_{};
    PhantomCore::NodeId backButtonId_{};
    PhantomCore::NodeId optionButtonId_{};
    PhantomCore::NodeId goButtonId_{};
};

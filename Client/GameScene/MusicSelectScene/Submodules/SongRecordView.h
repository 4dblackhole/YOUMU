#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "RecordFilterPanel.h"
#include "RecordPerfectLamp.h"
#include "Records/PlayRecordStore.h"
#include "Records/RecordWriter.h"
#include "Texts/TextCatalog.h"
#include "Presentation/UiKit.h"
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <variant>

struct SongCatalogPattern;

// Canvas owns nodes. This view owns their observers and record query/filter state.
class SongRecordView final
{
public:
    struct FilterClicked {};
    struct PageTurned {};
    struct RecordClicked { PlayRecord record; };
    using Click = std::variant<FilterClicked, PageTurned, RecordClicked>;

    // skin, theme: the game client's, which outlive every Scene and the views they own. database: the record file,
    // <game>/Data/Result/plays.sqlite3 in the game (GameDataPaths.h) or a test's own.
    SongRecordView(const TextCatalog& texts, PhantomCore::ScreenVisual2DManager& visuals, const SkinSetSelection& skin,
                   const UiTheme &theme, std::filesystem::path database)
        : texts_(texts), visuals_(visuals), skin_(skin), theme_(theme), database_(std::move(database)),
          filterPanel_(theme) {}
    // Makes the record column on the board.
    void InitializeContent(PhantomCore::Visual2DNode& board);
    void InitializeFilter(PhantomCore::Visual2DCanvas& canvas);
    // bounds: the column in the board's coordinates; nothing without InitializeContent.
    void SetBounds(PhantomCore::Rect bounds);
    void SetViewport(std::uint32_t height);
    void RefreshTexts();
    // selected: the selected chart, or null. options: the play options chosen now, read only when the list's condition
    // is made (the filter's Current options).
    void Update(const SongCatalogPattern* selected, const ChosenPlayOptions& options);
    // Moves the lamps of the 100% plays on screen on through their cycle.
    void AnimateLamps(double deltaSeconds);
    // The play options changed: the next Update makes the condition again, and reads the list from its first page when
    // that is another one.
    void PlayOptionsChanged() noexcept { conditionStale_ = true; }
    void Invalidate() noexcept { ++revision_; }
    // Once `save` has stored its record, shows the page that has it, one time; null asks for nothing. The page stays
    // when the save fails, when the filter or the selected chart leaves the record out, and when the player turned the
    // page, applied a filter, chose another chart or deleted a record before (KeepPage).
    void OpenPageOf(std::shared_ptr<const RecordSave> save) noexcept
    {
        awaited_ = std::move(save);
        target_.reset();
    }
    // Forgets a page still to be opened by OpenPageOf.
    void KeepPage() noexcept
    {
        awaited_.reset();
        target_.reset();
    }
    // Rows hint what they do not show (judgement counts, mode, time) on this tooltip.
    void SetTooltip(PhantomCore::Tooltip &tooltip) noexcept
    {
        tooltip_ = PhantomCore::Borrowed<PhantomCore::Tooltip>(tooltip);
    }
    void OpenFilter();
    void CloseFilter();
    [[nodiscard]] bool FilterVisible() const noexcept { return filterPanel_.IsVisible(); }
    [[nodiscard]] std::uint64_t FilterRevision() const noexcept { return filterPanel_.Revision(); }
    [[nodiscard]] const PhantomCore::Visual2DNode *QueryButton() const noexcept { return queryButton_.Get(); }
    // keys: what a focused text field took in this Update.
    void UpdateFilter(std::span<const PhantomCore::Action> actions, const PhantomCore::InputState& input,
                      const PhantomCore::KeyboardResult& keys);
    // What a click here means, or nothing when it was not on the records.
    [[nodiscard]] std::optional<Click> ProcessAction(const PhantomCore::Action& action);
    // The record whose row the pointer is on; a right-click there asks to delete it.
    [[nodiscard]] std::optional<PlayRecord> RecordAt(PhantomCore::NodeId hovered) const;
    // What the delete confirmation shows of a record: rank, score, accuracy, status, options and play time.
    [[nodiscard]] std::wstring DescribeRecord(const PlayRecord &record) const;
    // Deletes record `id` on the record worker, then reads the page again; a page left empty steps back one.
    void DeleteRecord(std::int64_t id);
    // Why the last delete failed, once; the record stays.
    [[nodiscard]] std::optional<std::string> TakeDeleteError() noexcept
    {
        return std::exchange(deleteError_, std::nullopt);
    }
    void Shutdown() noexcept;

private:
    void Layout();
    // Makes query_ from the filter, the chosen options and the selected chart; another one starts the list again.
    void RefreshCondition(const SongCatalogPattern &selected, const ChosenPlayOptions &options);
    // A filter that limits the records shows the query button inverted: cobalt fill, white icon.
    void RefreshQueryButton();
    // One worker run: a pending delete first, then the page read again.
    struct Page
    {
        std::size_t offset{}; // Of its first row in the list: the asked one, or that of the page OpenPageOf opens.
        std::vector<PlayRecord> rows;
        std::optional<std::string> deleteError;
        std::optional<std::string> loadError; // Why the page could not be read; then it has no rows.
    };
    // The selected chart as the song list read its files. Its version is made once for them: Update compares every frame.
    struct ShownChart
    {
        ChartSighting sighting;
        std::optional<std::string> chartHash, effectHash;
        [[nodiscard]] static ShownChart Of(const SongCatalogPattern &pattern);
        [[nodiscard]] bool Is(const SongCatalogPattern &pattern) const;
    };
    // Reads a page on the worker thread (see Page), of the list `condition` leaves, from `offset` on or from the start
    // of the page that has `target`.
    struct PageRequest
    {
        std::filesystem::path database;
        std::optional<ChartSighting> chart;
        std::string mode, condition;
        std::size_t offset{};
        std::optional<std::int64_t> deleteId, target;
    };
    [[nodiscard]] static Page Read(const PageRequest &request);
    void Show(const std::vector<PlayRecord>& records);
    // Takes the definitions and icons of the records' mode's options (Taiko: max strokes) when the selected mode
    // changes, and drops filters on options that mode does not declare.
    void UseModeOptions(const std::string &mode);
    // Each mode option's icon and value left of the date; returns where the details line ends.
    float ShowModeOptions(PhantomCore::Visual2DNode &row, const PlayRecord &record, float dateLeft);
    // Drops options from a row's top line, one per frame, until the measured text fits beside the score.
    void FitOptions();
    void ShowPager(bool visible);
    void ShowMessage(bool visible);
    void SetMessage(std::wstring message);
    PhantomCore::Borrowed<const TextCatalog> texts_;
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    // The game client's; it outlives the view (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiTheme> theme_;         // The same.
    const std::filesystem::path database_;
    RecordFilterPanel filterPanel_;
    RecordFilter filter_;
    std::future<Page> job_;
    std::optional<std::int64_t> pendingDelete_;
    // OpenPageOf's save until it ends, then the record whose page the next shown read opens.
    std::shared_ptr<const RecordSave> awaited_;
    std::optional<std::int64_t> target_;
    std::optional<std::string> deleteError_;
    // MusicSelectView's (SetTooltip); it outlives this view's use of it.
    PhantomCore::Borrowed<PhantomCore::Tooltip> tooltip_;
    std::optional<ShownChart> chart_; // The selected chart; none while the song has none.
    // The selected chart's base BPM, which turns a record's Overall Speed multiplier into the BPM it played at.
    std::optional<double> baseBpm_;
    std::string mode_, query_;
    // query_ no longer matches the filter, the chosen options or the selected chart (RefreshCondition).
    bool conditionStale_{true};
    // The selected mode's options and, in the same order, their icons (UseModeOptions).
    std::vector<ModeOptionDefinition> modeOptions_;
    std::vector<PhantomCore::ImageHandle> modeOptionIcons_;
    std::size_t offset_{};
    std::uint64_t revision_{1}, jobRevision_{}, displayRevision_{};
    bool next_{};
    // Rows on screen and their records, for opening one.
    std::vector<std::pair<PhantomCore::NodeId, PlayRecord>> shownRecords_;
    // Each row's option line, its score and the options still shown (FitOptions).
    struct OptionLine
    {
        // Nodes of a row under rows_; the lines end before the rows go.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> label, score;
        std::vector<std::wstring> tokens;
        std::size_t shown{};
    };
    std::vector<OptionLine> optionLines_;
    // The lamps of the 100% plays on screen, over nodes of their rows; they end before the rows go.
    std::vector<RecordPerfectLamp> perfectLamps_;
    // Where the lamps are in their cycle, in seconds.
    double lampSeconds_{};
    [[nodiscard]] float LampTurn() const noexcept;
    // The images of this view's nodes, leased again by InitializeContent (the previous Canvas is gone by then).
    // MusicSelectView declares this view before its Canvas handle, so Shutdown keeps them. Mode option icons stay
    // leased by path until then: rows of the previous mode still show theirs until the new records arrive.
    PhantomCore::ImageLease statusBand_;
    std::vector<PhantomCore::ImageLease> buttonIcons_;
    std::map<std::filesystem::path, PhantomCore::ImageLease> modeOptionLeases_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> panel_, selector_, messagePlate_, emptyMessage_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> queryButton_, queryIcon_, pagerPlate_, previousButton_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> nextButton_, rows_, pageLabel_;
};

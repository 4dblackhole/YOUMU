#include "SongRecordView.h"
#include <cmath>
#include "Presentation/SkinVisualComponent.h"
#include "App/AssetPaths.h"
#include "App/SkinSetSelection.h"
#include "App/GameDataPaths.h"
#include "Catalog/SongCatalog.h"
#include "Mode/PlayGameModeFactory.h"
#include "Presentation/AccuracyText.h"
#include "Texts/PlayOptionMarks.h"
#include "Presentation/RankName.h"
#include "Presentation/ScoreText.h"
#include "Presentation/UiKit.h"
#include "Records/RecordOptionText.h"
#include "SongSelectLayout.h"
#include "SongSelectionText.h"
#include "Texts/GameScene/MusicSelectScene/MusicSelectTexts.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <span>

using namespace PhantomCore;
using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;

    constexpr std::size_t PageSize = 6;
    // The column has no sheet behind it, so every row, notice and control sits on its own
    // plate over the chart BG. Rows run from the screen's left edge at one width; their
    // content starts at ContentLeft and ends at ContentRight, before the slanted end.
    constexpr float RowWidth = 336.0F, RowHeight = 52.0F, RowPitch = 58.0F, RowsTop = 56.0F;
    constexpr float ContentLeft = 48.0F, ContentRight = 308.0F;
    constexpr float ControlSize = 32.0F, PagerTop = 560.0F, PagerCenter = 192.0F, PagerWidth = 124.0F;
    // Each mode option on a row (Taiko: max strokes): its icon and value, left of the date. Every row shows them,
    // the default included (user decision), so rankings with different counts read apart.
    constexpr float ModeIconSize = 14.0F, ModeGap = 2.0F, ModeMargin = 8.0F;
    // The options sit at the top right, after the score (osu!'s place for mods).
    constexpr float ScoreSize = 20.0F, OptionSize = 13.0F, OptionTop = 8.0F, OptionHeight = 18.0F, OptionGap = 8.0F;

    // What one play was, the lamp its band shows (UI-02.30). A play that used the pause menu has no HP to fall short
    // of, so it is Practice, not Failed.
    enum class RecordStatus : std::size_t
    {
        Failed,
        Practice,
        // Cleared, by the gauge that decided the play (HpGaugeKind); a play before today's gauges counts as Normal.
        ClearedEasy,
        ClearedNormal,
        ClearedHard,
        ClearedLunatic,
        FullCombo,
        Perfect
    };
    struct RecordStatusStyle
    {
        std::string_view textKey;
        Color color;
    };
    // Indexed by RecordStatus: the name the tooltip starts with and the colour of the band.
    // The band of a 100% play is the edge of its lamp (RecordPerfectLamp), which is built over it.
    constexpr std::array<RecordStatusStyle, 8> StatusStyles{
        {{"Records.failed", theme::Danger},
         {"Records.practice", theme::InkSoft},
         {"Records.clearedEasy", theme::ClearedEasy},
         {"Records.clearedNormal", theme::ClearedNormal},
         {"Records.clearedHard", theme::ClearedHard},
         {"Records.clearedLunatic", theme::ClearedLunatic},
         {"Records.fullCombo", theme::FullCombo},
         {"Records.perfect", theme::PerfectEdge}}};
    // The clear of each gauge, in HpGaugeKind order. A play before today's gauges counts as a Normal clear, and
    // Floating is never the gauge that decided a play.
    constexpr std::array<RecordStatus, HpGaugeDescriptions.size()> ClearStatuses{
        RecordStatus::ClearedNormal, RecordStatus::ClearedNormal, RecordStatus::ClearedEasy,
        RecordStatus::ClearedNormal, RecordStatus::ClearedHard,   RecordStatus::ClearedLunatic};
    // The first that fits: left early, pause menu used, below the clear line, then the clear's grade.
    [[nodiscard]] RecordStatus StatusOf(const PlayRecord &record) noexcept
    {
        if (!record.completed)
            return RecordStatus::Failed;
        if (record.pauseMenuUsed)
            return RecordStatus::Practice;
        if (!record.cleared)
            return RecordStatus::Failed;
        if (record.accuracy.Units() >= AccuracyScore::MaximumUnits)
            return RecordStatus::Perfect;
        if (record.maximumCombo == record.totalNotes)
            return RecordStatus::FullCombo;
        const auto gauge = static_cast<std::size_t>(record.judgedGauge);
        return gauge < ClearStatuses.size() ? ClearStatuses[gauge] : RecordStatus::ClearedNormal;
    }
    [[nodiscard]] std::string_view StatusKey(const PlayRecord &record) noexcept
    {
        return StatusStyles[static_cast<std::size_t>(StatusOf(record))].textKey;
    }
    [[nodiscard]] Color StatusColor(const PlayRecord &record) noexcept
    {
        return StatusStyles[static_cast<std::size_t>(StatusOf(record))].color;
    }

    // Only what differs from a plain play, each part after " · ": the row's option letters (the texts' [PlayOptions]
    // table) and the metronome, which the row leaves out because it does not change the play.
    [[nodiscard]] std::wstring OptionTokens(const PlayRecord &record, const TextCatalog &texts,
                                            const std::optional<double> baseBpm)
    {
        std::wstring text;
        for (const auto &token : RecordOptionTokens(record.options, RecordOptionMarksOf(texts), baseBpm))
            text += L" · " + token;
        if (record.options.metronome)
            text += L" · " + std::wstring(texts.Get("PlayOptions.metronome"));
        return text;
    }

    // What a row does not show (the mode is the selector's, so it is left out): the status the band's colour
    // stands for, the judge level the play used and its combo, the judgement counts two to a line, every
    // option, each mode option (Taiko: the stroke count) and the time it was played (UTC, like the row's date).
    // Shown large to the right of the row (user decision).
    [[nodiscard]] TooltipContent RecordTooltip(const PlayRecord &record,
                                            const TextCatalog &texts,
                                            std::span<const ModeOptionDefinition> modeOptions,
                                            const std::optional<double> baseBpm)
    {
        std::wstring text = std::wstring(texts.Get(StatusKey(record))) + L"\n" +
                            std::format(L"{} {} · {} {}", texts.Get("Records.judge"), FormatJudgeLevel(record.judgeLevel.Value()),
                                        texts.Get("Records.combo"), record.maximumCombo);
        const auto &judgements = record.judgements;
        for (std::size_t i = 0; i < judgements.size(); ++i)
        {
            text += i % 2 == 0 ? L"\n" : L" · ";
            text += std::wstring(texts.Get(judgements[i].key)) + L" " + std::to_wstring(judgements[i].count);
        }
        if (const auto options = OptionTokens(record, texts, baseBpm); !options.empty())
            text += L"\n" + options.substr(3);
        for (const auto &definition : modeOptions)
            text += std::format(L"\n{} {}", texts.Get(definition.recordTextKey),
                                ModeOptionValue(record.options.modeOptions, definition));
        const auto played = std::chrono::sys_time<std::chrono::milliseconds>{std::chrono::milliseconds{record.playedAtMilliseconds}};
        text += std::format(L"\n{:%Y.%m.%d %H:%M} UTC", std::chrono::floor<std::chrono::minutes>(played));
        if (record.pauseMenuUsed)
            text += L" · " + std::wstring(texts.Get("Records.pauseMenuUsed"));
        TooltipContent hint{std::move(text)};
        hint.side = TooltipSide::Right;
        hint.large = true;
        return hint;
    }
} // namespace

void SongRecordView::InitializeContent(Visual2DNode& board)
{
    const auto &text = MusicSelect(*texts_);
    auto &panel = board.CreateChild("RecordPanel");
    panel.SetBounds(TopLeft(CalculateFrame(layout::CanvasSize.width).record, layout::CanvasSize.height));
    panel_ = panel;
    buttonIcons_.clear();
    modeOptionLeases_.clear();
    auto &selector = ui_kit::Dropdown(theme_->CompactDropdown(), panel, {}, {std::wstring(text.personalRecord)},
                                      "RecordSelector");
    selector_ = selector;
    ApplySkinPart(selector, *visuals_, *skin_, "Records.Selector", theme::Surface);
    // Icon-only controls; their names stay available to tooltips.
    const auto button = [this, &panel](const wchar_t *icon, const char *name,
                                       Borrowed<Visual2DNode> *glyphOut = nullptr) -> Visual2DNode & {
        auto &node = CreateButton(panel, {}, L"", name);
        ApplySpriteStyle(node, theme::Surface, PureWhite);
        SetCornerRadius(node, 2.0F);
        const auto &image = buttonIcons_.emplace_back(LeaseSkinImage(*visuals_, *skin_, Common(*skin_, icon)));
        auto &glyph = CreateSprite(node, {(ControlSize - 18.0F) * 0.5F, (ControlSize - 18.0F) * 0.5F, 18.0F, 18.0F},
                                   image.Get(), "Icon");
        RequireComponent<SpriteVisualComponent>(glyph).SetTint(theme::BrandText);
        if (glyphOut) *glyphOut = Borrowed<Visual2DNode>(glyph);
        return node;
    };
    // The magnifier; the button inverts while a filter is on.
    queryButton_ = button(L"Icons.search", "RecordQuery", &queryIcon_);
    RefreshQueryButton();
    statusBand_ = LeaseSkinImage(*visuals_, *skin_, skin_->Image("MusicSelect", "Records.Band"));
    pagerPlate_ = CreatePanel(panel, {}, "RecordPagerPlate");
    ApplyFlatStyle(*pagerPlate_, theme::SurfacePlate);
    SetCornerRadius(*pagerPlate_, 0.0F);
    previousButton_ = button(L"Icons.chev-left", "RecordPrevious");
    nextButton_ = button(L"Icons.chev-right", "RecordNext");
    pageLabel_ = CreateNumber(theme_->Fonts(), panel, {}, L"", 13.0F, 500, theme::InkSoft, "RecordPage",
                              TextAlignment::Center, false);
    rows_ = panel.CreateChild("RecordRows");
    // NO RECORD, loading and lookup errors use a row plate of their own.
    messagePlate_ = CreatePanel(panel, {}, "RecordMessagePlate");
    ApplySkinPart(*messagePlate_, *visuals_, *skin_, "Records.Row", theme::SurfacePlate, 0.0F);
    emptyMessage_ = CreateNumber(theme_->Fonts(), panel, {}, std::wstring(text.noRecord), 20.0F, 700, theme::Caption,
                                 "NoRecord",
                                  TextAlignment::Center, false);
}

void SongRecordView::RefreshQueryButton()
{
    if (!queryButton_ || !queryIcon_) return;
    const bool active = filter_.Limits();
    if (active) ApplySpriteStyle(*queryButton_, theme::Brand, theme::BrandDeep);
    else ApplySpriteStyle(*queryButton_, theme::Surface, PureWhite);
    RequireComponent<SpriteVisualComponent>(*queryIcon_).SetTint(active ? PureWhite : theme::BrandText);
}

void SongRecordView::InitializeFilter(Visual2DCanvas& canvas)
{
    filterPanel_.Initialize(canvas, *texts_, *skin_, visuals_.Get());
}

void SongRecordView::SetBounds(const Rect bounds)
{
    if (!panel_)
        return;
    panel_->SetBounds(bounds);
    Layout();
}

void SongRecordView::Layout()
{
    if (!rows_)
        return;
    const float height = panel_->NodeSize().height;
    selector_->SetBounds(TopLeft({ContentLeft, 16.0F, 248.0F, ControlSize}, height));
    queryButton_->SetBounds(TopLeft({ContentLeft + 256.0F, 16.0F, ControlSize, ControlSize}, height));
    rows_->SetBounds(TopLeft({0.0F, RowsTop, RowWidth, RowPitch * static_cast<float>(PageSize)}, height));
    messagePlate_->SetBounds(TopLeft({0.0F, RowsTop, RowWidth, RowHeight}, height));
    emptyMessage_->SetBounds(TopLeft({ContentLeft, RowsTop + 12.0F, ContentRight - ContentLeft, 28.0F}, height));
    pagerPlate_->SetBounds(TopLeft({PagerCenter - PagerWidth * 0.5F, PagerTop, PagerWidth, ControlSize}, height));
    previousButton_->SetBounds(TopLeft({PagerCenter - 24.0F - ControlSize, PagerTop, ControlSize, ControlSize},
                                       height));
    pageLabel_->SetBounds(TopLeft({PagerCenter - 24.0F, PagerTop, 48.0F, ControlSize}, height));
    nextButton_->SetBounds(TopLeft({PagerCenter + 24.0F, PagerTop, ControlSize, ControlSize}, height));
}

void SongRecordView::SetViewport(std::uint32_t height) { filterPanel_.SetViewport(height); }
void SongRecordView::OpenFilter() { filterPanel_.Open(filter_, modeOptions_); }
void SongRecordView::CloseFilter() { filterPanel_.Close(); }

void SongRecordView::UpdateFilter(std::span<const Action> actions, const InputState& input, const KeyboardResult& keys)
{
    for (const auto& action : actions) filterPanel_.ProcessAction(action);
    filterPanel_.ProcessInput(input, keys);
    if (auto applied = filterPanel_.TakeApplied())
    {
        filter_ = std::move(*applied);
        conditionStale_ = true;
        offset_ = 0;
        KeepPage();
        ++revision_;
        RefreshQueryButton();
    }
}

std::optional<SongRecordView::Click> SongRecordView::ProcessAction(const Action& action)
{
    if (action.Type() != ActionType::Clicked) return std::nullopt;
    if (queryButton_ && action.source == queryButton_->Id()) return FilterClicked{};
    if (previousButton_ && action.source == previousButton_->Id())
    {
        offset_ = offset_ >= PageSize ? offset_ - PageSize : 0;
        KeepPage();
        ++revision_;
        return PageTurned{};
    }
    if (nextButton_ && action.source == nextButton_->Id() && next_)
    {
        offset_ += PageSize;
        KeepPage();
        ++revision_;
        return PageTurned{};
    }
    const auto shown = std::ranges::find(shownRecords_, action.source, &std::pair<NodeId, PlayRecord>::first);
    if (shown == shownRecords_.end())
        return std::nullopt;
    return RecordClicked{shown->second};
}

void SongRecordView::ShowPager(const bool visible)
{
    // A chart with one page of history, or none, shows no page controls.
    const bool paged = visible && (offset_ > 0 || next_);
    pagerPlate_->SetVisible(paged);
    previousButton_->SetVisible(paged);
    nextButton_->SetVisible(paged);
    pageLabel_->SetVisible(paged);
    previousButton_->SetEnabled(offset_ > 0);
    nextButton_->SetEnabled(next_);
    RequireComponent<TextVisualComponent>(*pageLabel_).SetText(std::to_wstring(offset_ / PageSize + 1));
}

void SongRecordView::RefreshCondition(const SongCatalogPattern &selected, const ChosenPlayOptions &options)
{
    auto condition = filter_.Condition(options, selected.pattern.baseBpm, modeOptions_);
    if (condition == query_)
        return;
    query_ = std::move(condition);
    offset_ = 0;
    KeepPage();
    ++revision_;
}

float SongRecordView::LampTurn() const noexcept
{
    return static_cast<float>(lampSeconds_ / RecordPerfectLamp::CycleSeconds);
}

void SongRecordView::AnimateLamps(const double deltaSeconds)
{
    lampSeconds_ = std::fmod(lampSeconds_ + deltaSeconds, RecordPerfectLamp::CycleSeconds);
    for (RecordPerfectLamp &lamp : perfectLamps_)
        lamp.Show(LampTurn());
}

void SongRecordView::Update(const SongCatalogPattern* selected, const ChosenPlayOptions &options)
{
    if (!rows_)
        return;
    // Compared in place and copied only when the selection changed: this runs every frame.
    const std::string noMode;
    const auto &mode = selected ? selected->pattern.mode : noMode;
    const bool sameChart = selected ? chart_ && chart_->Is(*selected) : !chart_;
    baseBpm_ = selected ? std::optional<double>(selected->pattern.baseBpm) : std::nullopt;
    if (!sameChart || mode != mode_)
    {
        if (mode != mode_ && !mode.empty())
            UseModeOptions(mode);
        chart_ = selected ? std::optional{ShownChart::Of(*selected)} : std::nullopt;
        mode_ = mode;
        offset_ = 0;
        KeepPage();
        ++revision_;
        conditionStale_ = true;
    }
    if (selected != nullptr && std::exchange(conditionStale_, false))
        RefreshCondition(*selected, options);
    if (awaited_ && awaited_->Finished())
    {
        target_ = awaited_->RecordId();
        awaited_.reset();
        if (target_)
            ++revision_;
    }
    if (displayRevision_ != revision_)
    {
        displayRevision_ = revision_;
        next_ = false;
        ShowPager(false);
        // The option lines and the lamps end their borrows before their rows go.
        shownRecords_.clear();
        optionLines_.clear();
        perfectLamps_.clear();
        std::vector<NodeId> ids;
        for (const auto &child : rows_->Children())
        {
            ids.push_back(child->Id());
            if (tooltip_ != nullptr)
                tooltip_->Set(*child, {});
        }
        for (auto id : ids)
            static_cast<void>(rows_->RemoveChild(id));
        // A song without a chart leaves the record column empty.
        ShowMessage(chart_.has_value());
        SetMessage(std::wstring(texts_->Get("Records.loading")));
    }
    if (job_.valid() && job_.wait_for(std::chrono::seconds{0}) == std::future_status::ready)
    {
        auto page = job_.get();
        if (page.deleteError)
            deleteError_ = std::move(page.deleteError);
        const bool current = jobRevision_ == revision_;
        if (current)
        {
            offset_ = page.offset;
            target_.reset();
        }
        if (current && page.loadError)
        {
            ShowMessage(true);
            SetMessage(std::wstring(texts_->Get("Records.loadError")) + DecodeDisplayText(*page.loadError));
        }
        else if (current && chart_)
            Show(page.rows);
    }
    FitOptions();
    if (!job_.valid() && jobRevision_ != revision_)
    {
        jobRevision_ = revision_;
        const auto deleteId = std::exchange(pendingDelete_, std::nullopt);
        if (!chart_ && !deleteId)
            return;
        job_ = std::async(std::launch::async, Read,
                          PageRequest{database_, chart_ ? std::optional{chart_->sighting} : std::nullopt, mode_, query_, offset_,
                                      deleteId, target_});
    }
}

SongRecordView::ShownChart SongRecordView::ShownChart::Of(const SongCatalogPattern &pattern)
{
    return {{pattern.patternPath, ChartVersionOf(pattern).value_or(std::string{})}, pattern.chartHash, pattern.effectHash};
}

bool SongRecordView::ShownChart::Is(const SongCatalogPattern &pattern) const
{
    const bool sameFiles = chartHash == pattern.chartHash && effectHash == pattern.effectHash;
    return sameFiles && sighting.pattern == pattern.patternPath;
}

SongRecordView::Page SongRecordView::Read(const PageRequest &request)
{
    const PhantomCore::BackgroundWork work("read records");
    const PlayRecordStore store(request.database);
    Page page{.offset = request.offset};
    // The delete runs before the page is read again, on this worker, so the page never shows it. A failure keeps the
    // record and is reported.
    if (request.deleteId)
    {
        auto deleted = store.Delete(*request.deleteId);
        if (auto *problem = std::get_if<std::string>(&deleted))
            page.deleteError = std::move(*problem);
    }
    if (!request.chart)
        return page;
    if (request.target)
    {
        auto position = store.PositionOf(*request.chart, request.mode, request.condition, *request.target);
        if (auto *problem = std::get_if<std::string>(&position))
        {
            page.loadError = std::move(*problem);
            return page;
        }
        if (const auto &found = std::get<std::optional<std::size_t>>(position))
            page.offset = *found - *found % PageSize;
    }
    auto queried = store.Query(*request.chart, request.mode, request.condition, page.offset, PageSize + 1);
    // The page carries each row's judgement counts (its tooltip's); the detail is read only when a record is opened.
    if (auto *problem = std::get_if<std::string>(&queried))
        page.loadError = std::move(*problem);
    else
        page.rows = std::get<std::vector<PlayRecord>>(std::move(queried));
    return page;
}

void SongRecordView::ShowMessage(const bool visible)
{
    messagePlate_->SetVisible(visible);
    emptyMessage_->SetVisible(visible);
}

void SongRecordView::SetMessage(std::wstring message)
{
    // NO RECORD is a number-face line; loading and error sentences may need CJK glyphs.
    auto &text = RequireComponent<TextVisualComponent>(*emptyMessage_);
    if (UiFonts::NeedsCjkFace(message))
        text.SetFont(theme_->Fonts().Text(message));
    else
        text.SetFont(theme_->Fonts().Number(700, false).font);
    text.SetFontSize(message.size() > 24 ? 13.0F : 20.0F);
    text.SetText(std::move(message));
}

std::optional<PlayRecord> SongRecordView::RecordAt(const NodeId hovered) const
{
    if (hovered == 0)
        return std::nullopt;
    const auto shown = std::ranges::find(shownRecords_, hovered, &std::pair<NodeId, PlayRecord>::first);
    if (shown == shownRecords_.end())
        return std::nullopt;
    return shown->second;
}

std::wstring SongRecordView::DescribeRecord(const PlayRecord &record) const
{
    const std::wstring text = RankText(record.accuracy, *texts_) + L" · " + ScoreText(record.score) + L" · " +
                        AccuracyText(record.accuracy) + L"\n" + std::wstring(texts_->Get(StatusKey(record))) +
                        OptionTokens(record, *texts_, baseBpm_);
    const auto played =
        std::chrono::sys_time<std::chrono::milliseconds>{std::chrono::milliseconds{record.playedAtMilliseconds}};
    return text + std::format(L"\n{:%Y.%m.%d %H:%M} UTC", std::chrono::floor<std::chrono::minutes>(played));
}

void SongRecordView::DeleteRecord(const std::int64_t id)
{
    pendingDelete_ = id;
    KeepPage();
    ++revision_;
}

void SongRecordView::Show(const std::vector<PlayRecord> &records)
{
    // The last row of a later page was deleted: the page before it is the one to show.
    if (records.empty() && offset_ > 0)
    {
        offset_ = offset_ >= PageSize ? offset_ - PageSize : 0;
        ++revision_;
        return;
    }
    ShowMessage(records.empty());
    SetMessage(std::wstring(texts_->Get("MusicSelect.noRecord")));
    next_ = records.size() > PageSize;
    ShowPager(true);
    const float height = rows_->NodeSize().height;
    constexpr float mainLeft = ContentLeft + 58.0F;
    for (std::size_t i = 0; i < std::min(records.size(), PageSize); ++i)
    {
        const auto &r = records[i];
        // A row is a button: clicking it opens the record's result screen.
        auto &row = CreateButton(*rows_, TopLeft({0.0F, static_cast<float>(i) * RowPitch, RowWidth, RowHeight}, height),
                                 L"", "PlayRecord");
        shownRecords_.emplace_back(row.Id(), r);
        if (tooltip_ != nullptr)
            tooltip_->Set(row, RecordTooltip(r, *texts_, modeOptions_, baseBpm_));
        ApplySkinPart(row, *visuals_, *skin_, "Records.Row", theme::SurfacePlate, 0.0F);
        static_cast<void>(CreateNumber(theme_->Fonts(), row, {ContentLeft, 7.0F, 48.0F, 38.0F},
                                       RankText(r.accuracy, *texts_), 20.0F,
                                       800, theme::BrandText, "Rank", TextAlignment::Center));
        // The play's status is a band along the plate's slanted right end, in the colour its chip had
        // (user decision 2026-11-22); the tooltip's first line names it.
        auto &band = CreateSprite(row, {0.0F, 0.0F, RowWidth, RowHeight}, statusBand_.Get(), "Status");
        RequireComponent<SpriteVisualComponent>(band).SetTint(StatusColor(r));
        if (StatusOf(r) == RecordStatus::Perfect)
            perfectLamps_.emplace_back(row, statusBand_.Get(), Float2{RowWidth, RowHeight}).Show(LampTurn());

        // Top line: the score, then the options that change the play at the right end. Options that do
        // not fit beside the score go, last first, with "…" (FitOptions).
        auto &score = CreateNumber(theme_->Fonts(), row, {mainLeft, 5.0F, 150.0F, 24.0F}, ScoreText(r.score),
                                   ScoreSize, 800, theme::Ink,
                                   "Score");
        auto tokens = RecordOptionTokens(r.options, RecordOptionMarksOf(*texts_), baseBpm_);
        auto &options = CreateNumber(theme_->Fonts(), row, {mainLeft, OptionTop, ContentRight - mainLeft, OptionHeight},
                                     JoinRecordOptions(tokens, tokens.size()), OptionSize, 700, theme::BrandText,
                                     "Options", TextAlignment::Trailing, false);
        optionLines_.push_back({Borrowed<Visual2DNode>(options), Borrowed<Visual2DNode>(score), std::move(tokens), 0});
        optionLines_.back().shown = optionLines_.back().tokens.size();

        // Bottom line: the accuracy, the mode options and the date.
        const auto timestamp =
            std::chrono::sys_time<std::chrono::milliseconds>{std::chrono::milliseconds{r.playedAtMilliseconds}};
        auto date = std::format(L"{:%Y.%m.%d}", std::chrono::floor<std::chrono::days>(timestamp));
        const float accuracyRight = ShowModeOptions(row, r, ContentRight - EstimateCaptionWidth(date, 13.0F));
        static_cast<void>(CreateNumber(theme_->Fonts(), row,
                                       {mainLeft, 29.0F, std::max(accuracyRight - mainLeft, 1.0F), 18.0F},
                                       AccuracyText(r.accuracy), 13.0F, 500, theme::Caption, "Accuracy",
                                       TextAlignment::Leading, false));

        static_cast<void>(CreateNumber(theme_->Fonts(), row, {ContentRight - 84.0F, 29.0F, 84.0F, 18.0F},
                                       std::move(date), 13.0F, 500,
                                       theme::Caption, "Date", TextAlignment::Trailing, false));
    }
}

void SongRecordView::FitOptions()
{
    for (auto &line : optionLines_)
    {
        // The room right of the score, measured once the renderer has laid the score out.
        const auto &scoreText = RequireComponent<TextVisualComponent>(*line.score);
        const float scoreWidth = CaptionWidth(scoreText);
        const float lineWidth = line.label->NodeSize().width;
        const float room = std::max(lineWidth - scoreWidth - OptionGap, 0.0F);
        line.label->SetClipRect({lineWidth - room, 0.0F, room, OptionHeight});
        // A changed text is measured the frame after, so one option goes per frame until the rest fit.
        auto &text = RequireComponent<TextVisualComponent>(*line.label);
        const auto measured = text.MeasuredSize();
        const bool fits = !measured || measured->width <= room + 0.5F;
        if (fits || line.shown == 0)
            continue;
        --line.shown;
        text.SetText(JoinRecordOptions(line.tokens, line.shown));
    }
}

void SongRecordView::UseModeOptions(const std::string &mode)
{
    auto definitions = ModeOptionDefinitions(mode);
    // Another mode with the same options (or the same mode again after no chart was selected) keeps what is here.
    if (definitions == modeOptions_ && modeOptionIcons_.size() == modeOptions_.size())
        return;
    modeOptions_ = std::move(definitions);
    modeOptionIcons_.clear();
    for (const auto &definition : modeOptions_)
    {
        auto path = Result(*skin_, definition.iconKey);
        auto found = modeOptionLeases_.find(path);
        if (found == modeOptionLeases_.end())
        {
            auto lease = LeaseSkinImage(*visuals_, *skin_, path);
            found = modeOptionLeases_.emplace(std::move(path), std::move(lease)).first;
        }
        modeOptionIcons_.push_back(found->second.Get());
    }
    // A filter on another mode's options does not apply to this mode's records: those keys are dropped.
    const bool foreign = std::ranges::any_of(filter_.modeOptions.All(), [this](const auto &entry)
                                             { return FindModeOption(modeOptions_, entry.first) == nullptr; });
    if (!foreign)
        return;
    RecordFilter kept = filter_;
    kept.modeOptions = {};
    for (const auto &[key, value] : filter_.modeOptions.All())
        if (FindModeOption(modeOptions_, key) != nullptr)
            kept.modeOptions.Set(key, value);
    filter_ = std::move(kept);
    conditionStale_ = true;
    RefreshQueryButton();
}

float SongRecordView::ShowModeOptions(Visual2DNode &row, const PlayRecord &record, const float dateLeft)
{
    // Right to left from the date, each option's icon and value; returns where the details line must end.
    float right = dateLeft;
    for (std::size_t index = modeOptions_.size(); index-- > 0;)
    {
        const auto &definition = modeOptions_[index];
        const auto name = ModeOptionNodeName(definition.key); // MaxStrokes, MaxStrokes.Icon
        auto value = std::to_wstring(ModeOptionValue(record.options.modeOptions, definition));
        const float valueWidth = EstimateCaptionWidth(value, 13.0F) + 2.0F;
        const float left = right - ModeMargin - valueWidth - ModeGap - ModeIconSize;
        auto &icon = CreateSprite(row, TopLeft({left, 31.0F, ModeIconSize, ModeIconSize}, RowHeight),
                                  modeOptionIcons_[index], name + ".Icon");
        RequireComponent<SpriteVisualComponent>(icon).SetTint(theme::Caption);
        static_cast<void>(CreateNumber(theme_->Fonts(), row, {left + ModeIconSize + ModeGap, 29.0F, valueWidth, 18.0F},
                                       std::move(value), 13.0F, 500, theme::Caption, name, TextAlignment::Leading,
                                       false));
        right = left;
    }
    return right == dateLeft ? right : right - ModeMargin;
}

void SongRecordView::RefreshTexts()
{
    const auto& text = MusicSelect(*texts_);
    if (selector_.Get())
    {
        ui_kit::DropdownOf(*selector_).SetItems({std::wstring(text.personalRecord)});
    }
    if (queryButton_.Get())
        ++revision_;
    filterPanel_.RefreshTexts();
}

void SongRecordView::Shutdown() noexcept
{
    filterPanel_.Shutdown();
    KeepPage();
    panel_.Reset();
    selector_.Reset();
    messagePlate_.Reset();
    emptyMessage_.Reset();
    pageLabel_.Reset();
    queryButton_.Reset();
    queryIcon_.Reset();
    pagerPlate_.Reset();
    previousButton_.Reset();
    nextButton_.Reset();
    rows_.Reset();
    shownRecords_.clear();
    optionLines_.clear();
    perfectLamps_.clear();
    // The mode option icons are chosen again (UseModeOptions) when a selection reaches the next content.
    mode_.clear();
    modeOptions_.clear();
    modeOptionIcons_.clear();
    // MusicSelectView destroys its tooltip after this.
    tooltip_.Reset();
    ++revision_;
}

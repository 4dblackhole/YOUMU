#include "Presentation/HpGaugeColors.h"
#include "TaikoResultLayout.h"
#include "TaikoResultView.h"
#include "Texts/GameScene/ResultScene/ResultTexts.h"
#include "Utf8/Utf8.h"
#include "Presentation/AccuracyText.h"
#include "Presentation/DisplayText.h"
#include "Contract/ContractFailure.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string>
#include <utility>

using namespace PhantomCore;

using namespace taiko_result_ui::layout;
namespace
{
    std::wstring Decode(std::string_view text)
    {
        if (text.empty())
            return std::wstring(display_text::NoValue);
        return utf8::ToWideOr(text, L"�");
    }
    constexpr Color White{1, 1, 1, 1};
    constexpr float ColumnRight = Margin + LeftWidth;
} // namespace
void TaikoResultView::BuildSongBanner(Visual2DNode &root)
{
    const float width = columns_.width;
    Image(root, {0, 0, width, BannerHeight}, images_.banner.Get(), "Result.SongBanner");
    Image(root, {32, 21, 93, 30}, images_.modeBadge.Get(), "Result.ModeBadge");
    Image(root, {50, 28, 16, 16}, images_.modeIcon.Get(), "Result.ModeIcon");
    NumberLabel(root, {70, 21, 52, 30}, std::wstring(texts_->Get("Result.modeName")), {12, 800, White}, false);

    // Right block: difficulty name with its difficulty-value badge, then the chart creator.
    // Both rows start at the same x and the block ends at the right margin.
    const auto pattern = Decode(result_.summary.patternName);
    const auto creator =
        context_.patternCreator.empty() ? std::wstring(display_text::NoValue) : context_.patternCreator;
    constexpr float badgeWidth = 40, badgeGap = 8, creatorIconSize = 14, creatorGap = 6;
    const float patternWidth = taiko_result_ui::layout::EstimateTextWidth(pattern, 16);
    const float creatorWidth = taiko_result_ui::layout::EstimateTextWidth(creator, 13);
    const float blockWidth = std::clamp(std::max(patternWidth + badgeGap + badgeWidth, creatorIconSize + creatorGap + creatorWidth),
                                        82.0F, width * 0.34F);
    const float blockX = width - Margin - blockWidth;
    const float nameWidth = std::min(patternWidth, blockWidth - badgeGap - badgeWidth);
    Label(root, {blockX, 14, nameWidth + 2, 24}, pattern, {16, 700, BrandText});
    // The difficulty value has no formula yet, so the badge shows a dash.
    Fill(root, {blockX + nameWidth + badgeGap, 15, badgeWidth, 22}, ui_colors::theme::Badge, "Result.LevelBadge");
    NumberLabel(root, {blockX + nameWidth + badgeGap, 15, badgeWidth, 22}, std::wstring(display_text::NoValue),
                {14, 800, BrandText, TextAlignment::Center});
    Image(root, {blockX, 41, creatorIconSize, creatorIconSize}, images_.creatorIcon.Get(), "Result.CreatorIcon", Ink);
    auto &creatorLine = Label(root, {blockX + creatorIconSize + creatorGap, 38, blockWidth - creatorIconSize - creatorGap, 20},
                              creator, {13, 600, Ink});
    Hint(creatorLine, {std::wstring(texts_->Get("Tooltips.chartBy"))});

    constexpr float titleX = 145;
    const float titleWidth = std::max(blockX - 20 - titleX, 1.0F);
    Label(root, {titleX, 11, titleWidth, 30},
          context_.songTitle.empty() ? std::wstring(display_text::NoValue) : context_.songTitle, {24, 900, Ink});
    Label(root, {titleX, 41, titleWidth, 20},
          context_.songArtist.empty() ? std::wstring(display_text::NoValue) : context_.songArtist,
          {14, 700, Caption});
}
void TaikoResultView::BuildHpGraph(Visual2DNode &root)
{
    const auto &text = Result(*texts_);
    const auto &summary = result_.summary;
    // The gauge that decided the result: its curve, its clear line when it has one, and its name in its colour.
    const HpGaugeState *const judged = summary.JudgedHp();
    const bool applicable = judged != nullptr && judged->applicable;
    const std::optional<double> clearPercent =
        judged == nullptr ? std::optional(LegacyHpClearPercent) : HpClearPercentOf(judged->kind);
    // The title row carries the gauge's name, the failure mark and the pause/Rewind usage so
    // nothing is written over the curve.
    Label(root, {Margin, 107, 24, 16}, std::wstring(texts_->Get("Result.hp")), {13, 700, Caption});
    float titleEnd = Margin + 28;
    // A record played before today's gauges has no gauge to name.
    if (applicable && judged->kind != HpGaugeKind::Legacy)
    {
        const std::wstring name(texts_->Get(std::string("HpGauge.") + std::string(FindHpGauge(judged->kind)->name)));
        const float width = taiko_result_ui::layout::EstimateTextWidth(name, 12) + 8;
        auto &label = Label(root, {titleEnd, 105, width, 20}, name, {12, 800, HpGaugeColor(judged->kind)});
        label.SetName("Result.HpGauge");
        titleEnd += width;
    }
    const bool failedCompletedPlay =
        summary.endReason == PlayEndReason::Completed && summary.CanUseHp() && !summary.IsCleared();
    if (failedCompletedPlay && std::ranges::any_of(summary.hpGauges, [](const auto &hp) { return hp.applicable; }))
    {
        const std::wstring failed(text.failed);
        const float chipWidth = taiko_result_ui::layout::EstimateTextWidth(failed, 12) + 16;
        Fill(root, {titleEnd, 105, chipWidth, 20}, ui_colors::theme::DangerSurface, "Result.FailureChip");
        auto &label = Label(root, {titleEnd, 105, chipWidth, 20}, failed,
                            {12, 800, ui_colors::theme::Danger, TextAlignment::Center});
        label.SetName("Result.Failure");
    }
    std::wstring usage;
    if (summary.pauseMenuUsed)
        usage = text.pauseUsed;
    if (std::ranges::any_of(summary.controls, [](const auto &control)
                           { return control.type == PlayControlType::Rewind; }))
    {
        if (!usage.empty()) usage += L" · ";
        usage += text.rewindUsed;
    }
    if (!usage.empty())
    {
        auto &label = Label(root, {Margin + 100, 107, LeftWidth - 100, 16}, std::move(usage),
                            {12, 700, Caption, TextAlignment::Trailing});
        label.SetName("Result.ControlUsage");
    }

    Fill(root, HpChart, ui_colors::theme::Plot, "Result.HpChart");
    for (int line = 0; line <= 4; ++line)
        Fill(root, {HpPlot.x, HpPlot.y + HpPlot.height * static_cast<float>(line) / 4, HpPlot.width, 1},
             ui_colors::theme::Grid);
    // Axis: 100, the gauge's clear threshold and 0. No text inside the plot.
    const auto axisLabel = [&](double percent, Color color)
    {
        const float y = HpPlot.y + HpPlot.height * static_cast<float>(1.0 - percent / 100.0);
        Label(root, {HpChart.x, y - 8, HpPlot.x - HpChart.x - 8, 16}, Format(L"{:.0f}%", percent),
              {12, 700, color, TextAlignment::Trailing});
    };
    axisLabel(100, ResultColor(0x4A6C9C));
    if (clearPercent)
        axisLabel(*clearPercent, ui_colors::theme::Brand);
    axisLabel(0, ResultColor(0x4A6C9C));
    if (!summary.hpHistory || !applicable)
        Label(root, {HpPlot.x, HpPlot.y + HpPlot.height * 0.72F - 10, HpPlot.width, 20}, std::wstring(text.noHpData),
              {13, 700, ResultColor(0x5B7194), TextAlignment::Center});
}
void TaikoResultView::BuildJudgements(Visual2DNode &root)
{
    // The result names its judgements in its own order; one marker colour each.
    const auto judgements = result_.JudgementCounts();
    if (judgements.size() != Markers.size())
        FailContract("Taiko result judgements must match the judgement markers.");
    // Two columns of four: MAX..GOOD on the left, BAD..POOR on the right.
    constexpr float top = 346, rowHeight = 32, columnWidth = 160, columnStep = 180;
    constexpr float slant = -14.0F * std::numbers::pi_v<float> / 180.0F;
    for (std::size_t i = 0; i < judgements.size(); ++i)
    {
        const float x = Margin + static_cast<float>(i / 4) * columnStep;
        const float y = top + static_cast<float>(i % 4) * rowHeight;
        // Slanted judgement-colour mark with a thin dark edge so white MAX stays visible.
        for (const auto &[inset, color] : {std::pair{0.0F, ResultColor(0x0F2A47, .25F)}, std::pair{1.0F, Markers[i]}})
        {
            auto &mark = Fill(root, {x + 2 + inset, y + 8 + inset, 5 - inset * 2, 16 - inset * 2}, color,
                              "Result.JudgementMark");
            mark.SetPivot({.5F, .5F});
            mark.SetPosition({x + 4.5F, Height - (y + 16)});
            mark.Transform().SetRotationRollPitchYaw(0.0F, 0.0F, slant);
        }
        NumberLabel(root, {x + 14, y, 96, rowHeight - 1}, std::wstring(texts_->Get(judgements[i].key)),
                    {14, 700, InkSoft});
        NumberLabel(root, {x + 60, y, columnWidth - 60, rowHeight - 1}, std::to_wstring(judgements[i].count),
                    {22, 800, Ink, TextAlignment::Trailing});
        Fill(root, {x, y + rowHeight - 1, columnWidth, 1}, ui_colors::theme::Rule);
    }
}
void TaikoResultView::BuildGroups(Visual2DNode &root)
{
    // Note Statistics: notes that added to the combo out of each group's notes, then ticks taken out of all ticks.
    const auto &text = Result(*texts_);
    Label(root, {Margin, 486, LeftWidth, 20}, std::wstring(text.groupTitle), {14, 900, Ink});
    constexpr float top = 512, rowHeight = 28;
    const auto ratio = [&](std::size_t part, std::size_t whole) { return Format(text.ratioFormat, part, whole); };
    std::array<std::pair<std::wstring_view, std::wstring>, 4> rows{};
    for (std::size_t i = 0; i < result_.groups.size(); ++i)
        rows[i] = {text.groups[i], ratio(result_.groups[i].succeeded, result_.groups[i].total)};
    rows[3] = {text.ticks, ratio(result_.acceptedTicks, result_.acceptedTicks + result_.missedTicks)};
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const float y = top + static_cast<float>(i) * rowHeight;
        Label(root, {Margin, y, 220, rowHeight - 4}, std::wstring(rows[i].first), {13, 400, InkSoft});
        auto &value = NumberLabel(root, {ColumnRight - 160, y, 160, rowHeight - 4}, rows[i].second,
                                  {17, 800, Ink, TextAlignment::Trailing});
        value.SetName("Result.NoteStatistics." + std::to_string(i));
        Fill(root, {Margin, y + rowHeight - 4, LeftWidth, 1}, ui_colors::theme::Rule);
    }
    const auto &summary = result_.summary;
    Label(root, {Margin, 629, LeftWidth, 16},
          Format(text.noteCounts, summary.totalNotes, summary.processedNotes, summary.unprocessedNotes),
          {12, 400, Caption});
}
void TaikoResultView::PlaceAccuracyPercent()
{
    const auto *number = canvas_->FindNode(accuracyNumberId_);
    auto *percent = canvas_->FindNode(accuracyPercentId_);
    const auto *text = number != nullptr ? number->GetComponent<TextVisualComponent>() : nullptr;
    const auto measured = text != nullptr ? text->MeasuredSize() : std::nullopt;
    if (percent == nullptr || !measured || percentPlacedFor_ == measured->width)
        return;
    percentPlacedFor_ = measured->width;
    percent->SetBounds(Bounds(AccuracyPercentBounds(measured->width)));
}
void TaikoResultView::BuildSummary(Visual2DNode &root)
{
    const auto &text = Result(*texts_);
    BuildHpGraph(root);
    // One summary line: accuracy is the primary figure, maximum combo the smaller
    // one whose right edge lines up with the judgement counts below.
    Label(root, {Margin, 240, 200, 16}, std::wstring(text.accuracy), {13, 700, Caption});
    Label(root, {ColumnRight - 160, 240, 160, 16}, std::wstring(texts_->Get("Result.maximumCombo")),
          {13, 700, Caption, TextAlignment::Trailing});
    const auto accuracy = AccuracyText(result_.summary.accuracy);
    const auto number = accuracy.substr(0, accuracy.size() - 1);
    auto &accuracyLabel = NumberLabel(root, {Margin, 258, 250, 56}, number, {AccuracySize, 800, Ink});
    accuracyLabel.SetName("Result.Accuracy");
    accuracyNumberId_ = accuracyLabel.Id();
    // The sign follows the number's drawn width (PlaceAccuracyPercent); until it is drawn, the estimate places it.
    accuracyPercentId_ = NumberLabel(root, AccuracyPercentBounds(EstimateNumberWidth(number, AccuracySize)), L"%",
                                     {22, 700, InkSoft}, false).Id();
    percentPlacedFor_.reset();
    // The maximum combo out of the notes that can add to it (one per logical note), right under its caption.
    auto &combo = NumberLabel(root, {ColumnRight - 200, 258, 200, 40},
                              Format(text.ratioFormat, result_.summary.maximumCombo, result_.summary.totalNotes),
                              {28, 800, Ink, TextAlignment::Trailing});
    combo.SetName("Result.MaximumCombo");
    Fill(root, {Margin, 337, LeftWidth, 1}, ui_colors::theme::RuleStrong);
    BuildJudgements(root);
    BuildGroups(root);
}

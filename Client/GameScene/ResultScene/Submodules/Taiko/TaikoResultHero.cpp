#include "Presentation/UiFonts.h"
#include "Texts/PlayOptionMarks.h"
#include "Taiko/TaikoModeOptions.h"
#include "TaikoResultLayout.h"
#include "TaikoResultView.h"
#include "Contract/ContractFailure.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <utility>
#include <vector>
using namespace PhantomCore;

using namespace taiko_result_ui::layout;
namespace
{
    constexpr Color White{1, 1, 1, 1};
    std::wstring GroupedDigits(std::uint64_t value)
    {
        auto digits = std::to_wstring(value);
        for (auto position = static_cast<std::ptrdiff_t>(digits.size()) - 3; position > 0; position -= 3)
            digits.insert(static_cast<std::size_t>(position), 1, L',');
        return digits;
    }
    double Hundredths(const double value)
    {
        return std::round(value * 100) / 100;
    }
} // namespace
void TaikoResultView::BuildHero(Visual2DNode &root)
{
    // Centre column: the rank and score sit inside a ring whose band shows each
    // judgement's share, clockwise from the gold mark at 12 o'clock.
    const float centerX = columns_.centerX + columns_.sideWidth * 0.5F;
    Image(root, {centerX - RingSize * 0.5F, RingCenterY - RingSize * 0.5F, RingSize, RingSize}, images_.rankRing.Get(),
          "Result.RankRing");
    if (result_.summary.playOptions.autoPlay)
    {
        const Rect plate{centerX - AutoPlayPlate.width * 0.5F, AutoPlayTop, AutoPlayPlate.width, AutoPlayPlate.height};
        Fill(root, plate, ui_colors::theme::Brand, "Result.AutoPlay");
        Label(root, plate, std::wstring(texts_->Get("Replay.autoPlay")),
              {AutoPlayTextSize, 800, White, TextAlignment::Center})
            .SetName("Result.AutoPlayText");
    }
    const auto judgements = result_.JudgementCounts();
    if (judgements.size() != taiko_result_ui::RingJudgementCount)
        FailContract("Taiko result judgements must match the judgement ring.");
    std::array<std::size_t, taiko_result_ui::RingJudgementCount> counts{};
    for (std::size_t i = 0; i < counts.size(); ++i)
        counts[i] = judgements[i].count;
    // One row per physical pixel keeps the band edge as fine as the screen allows.
    const float pixelsPerUnit = PixelsPerUnit();
    ring_ = taiko_result_ui::BuildJudgementRing(counts, Markers, {centerX, Height - RingCenterY}, RingInnerRadius,
                                                RingOuterRadius, pixelsPerUnit > 0 ? std::max(1.0F / pixelsPerUnit, 0.25F) : 1.0F);
    // ring_ keeps only the slices, for the pointer.
    ShowDrawnOnce(root, {centerX - RingOuterRadius, Height - RingCenterY - RingOuterRadius, RingOuterRadius * 2,
                         RingOuterRadius * 2}, std::exchange(ring_.rectangles, {}), "Result.RingSlices");

    constexpr Rect rankBox{-118, 260, 236, 118};
    const auto nativeSize = visuals_->GetImageSize(images_.rankImage.Get()).value_or(Size{});
    if (nativeSize.width <= 0 || nativeSize.height <= 0)
        FailContract("Result rank image must have a non-zero size.");
    const float scale = std::min(rankBox.width / nativeSize.width, rankBox.height / nativeSize.height);
    const float width = nativeSize.width * scale, height = nativeSize.height * scale;
    Image(root,
          {centerX + rankBox.x + (rankBox.width - width) * 0.5F, rankBox.y + (rankBox.height - height) * 0.5F, width, height},
          images_.rankImage.Get(), "Result.Rank");
    auto &score = NumberLabel(root, {centerX - 170, 376, 340, 44}, GroupedDigits(result_.summary.score),
                              {40, 800, Ink, TextAlignment::Center});
    score.SetName("Result.Score");
    Hint(score, {std::wstring(texts_->Get("Tooltips.score"))});
    BuildOptions(root);

    // Slice tooltip: hidden until the pointer rests on the band.
    auto &tooltip = Fill(root, {0, 0, 10, 26}, ui_colors::theme::BrandDeep, "Result.RingTooltip");
    tooltip.SetZIndex(20);
    tooltip.SetVisible(false);
    auto &caption = CreateLabel(tooltip, {0, 0, 10, 26}, L"", "Result.RingTooltipText");
    auto &captionText = *caption.GetComponent<TextVisualComponent>();
    captionText.SetFont(theme_->Fonts().Text());
    captionText.SetFontSize(12);
    captionText.SetFontWeight(700);
    captionText.SetTextColor(White);
    captionText.SetHorizontalAlignment(TextAlignment::Center);
    tooltipId_ = tooltip.Id();
}
void TaikoResultView::UpdateRingTooltip(std::optional<Point> pointer)
{
    auto *tooltip = tooltipId_ ? canvas_->FindNode(tooltipId_) : nullptr;
    if (!tooltip)
        return;
    std::optional<taiko_result_ui::RingSlice> slice;
    Point local{};
    if (pointer && contentScale_ > 0)
    {
        local = {(pointer->x - contentOrigin_.x) / contentScale_, (pointer->y - contentOrigin_.y) / contentScale_};
        slice = taiko_result_ui::RingSliceAt(ring_, local);
    }
    if (!slice)
    {
        if (hoveredSlice_)
            tooltip->SetVisible(false);
        hoveredSlice_.reset();
        return;
    }
    constexpr float height = 26;
    // While the pointer stays on the same slice only the tooltip moves; its text is written on entering a slice.
    const bool sameSlice = hoveredSlice_ && hoveredSlice_->judgement == slice->judgement;
    const float width = sameSlice ? hoveredSlice_->width : WriteRingTooltipText(*tooltip, *slice, height);
    const float x = std::clamp(local.x - width * 0.5F, 4.0F, columns_.width - width - 4.0F);
    tooltip->SetBounds({x, local.y + 12, width, height});
    tooltip->SetVisible(true);
    hoveredSlice_ = HoveredSlice{slice->judgement, width};
}
float TaikoResultView::WriteRingTooltipText(Visual2DNode &tooltip, const taiko_result_ui::RingSlice &slice,
                                            const float height) const
{
    // The ring was built from the result's own judgement order, so the slice index names the same judgement.
    const auto judgements = result_.JudgementCounts();
    std::size_t total = 0;
    for (const auto &entry : ring_.slices)
        total += entry.count;
    // Same truncation as accuracy: the share never rounds up.
    const auto hundredths = total ? slice.count * 10'000 / total : 0;
    auto text = std::format(L"{} {} · {}.{:02}%", texts_->Get(judgements.at(slice.judgement).key), slice.count, hundredths / 100,
                            hundredths % 100);
    const float width = taiko_result_ui::layout::EstimateTextWidth(text, 12) + 20;
    auto &caption = *tooltip.Children().front();
    caption.SetBounds({0, 0, width, height});
    caption.GetComponent<TextVisualComponent>()->SetText(std::move(text));
    return width;
}
void TaikoResultView::BuildOptions(Visual2DNode &root)
{
    // Option tiles under the ring, like osu!'s mod icons: only the options that differ from a plain
    // play (the mode is the badge at the top left; user decision: no mode tile). A tile is the
    // skin's white tile tinted (gold Accelerate, cobalt others) with a line icon and a short value
    // under it. Resting on a tile names the option and its settings. A new option adds one tile.
    using ui_colors::theme::Brand, ui_colors::theme::BrandDeep, ui_colors::theme::Sun;
    const auto &o = result_.summary.playOptions;
    struct Tile
    {
        std::string key;
        ImageHandle icon;
        std::wstring caption;
        TooltipContent hint;
        Color fill{Brand};
        Color ink{White};
        std::wstring glyph{}; // Drawn in place of a missing icon.
    };
    const auto text = [&](const char *key) { return std::wstring(texts_->Get(key)); };
    const auto option = [&](const char *key) { return std::wstring(texts_->Get(std::string("PlayOptions.") + key)); };
    // Every value in the play options' own units (FormatMultiplier and the rest, the texts' [PlayOptions] table).
    const PlayOptionUnits units = PlayOptionUnitsOf(*texts_);
    std::vector<Tile> tiles;
    if (o.accelerate != 1.0)
    {
        auto note = FormatMultiplier(o.accelerate, units);
        if (o.preserveMusicPitch)
            note += L" · " + option("musicPitch");
        if (o.preserveHitSoundPitch)
            note += L" · " + option("hitPitch");
        tiles.push_back({"accelerate", images_.options.accelerate.Get(), FormatMultiplier(o.accelerate, units),
                         {option("accelerate"), {}, std::move(note)}, Sun, BrandDeep});
    }
    if (o.mirror)
        tiles.push_back({"mirror",
                         images_.options.mirror.Get(),
                         text("PlayOptions.mirrorTile"),
                         {option("mirror"), {}, option("mirrorDetail")}});
    if (o.random.enabled)
    {
        const double percent = Hundredths(o.random.attemptProbability * 100);
        tiles.push_back({"random", images_.options.random.Get(), FormatPercent(percent, units),
                         {option("random"), {},
                          std::format(L"{} {} · {} {}", option("probability"), FormatPercent(percent, units),
                                      option("seed"), o.random.seed)}});
    }
    if (o.judgeLevel)
    {
        const double level = o.judgeLevel->Value();
        tiles.push_back({"judgeLevel", images_.options.judgeLevel.Get(), std::format(L"{:g}", Hundredths(level)),
                         {option("judgeLevel"), {}, std::format(L"{:.2f}", level)}});
    }
    if (o.scrollUnit == PlayOptions::ScrollUnit::Bpm || o.scrollSpeed != 1.0)
    {
        tiles.push_back({"scrollSpeed", images_.options.scrollSpeed.Get(), FormatOverallSpeed(o, units),
                         {option("scrollSpeed"), {}, FormatOverallSpeed(o, units)}});
    }
    // The metronome only adds a click; it does not change the play, so it has no tile (user decision 2026-11-22).
    if (o.ignoreScrollEffects)
        tiles.push_back({"ignoreScrollEffects",
                         images_.options.ignoreScrollEffects.Get(),
                         text("PlayOptions.ignoreScroll"),
                         {option("ignoreScroll")}});
    // The default stroke count is a plain play; another one shows the afterimage icon and the count.
    if (const int strokes = TaikoMaxStrokes(o); strokes != TaikoDefaultStrokes)
        tiles.push_back({"maxStrokes", images_.options.maxStrokes.Get(), std::to_wstring(strokes),
                         {option("maxStrokes"), {}, std::to_wstring(strokes)}});
    // The default gauge is a plain play, and a record played before today's gauges chose none; another chosen gauge
    // shows its name.
    const bool chosen = o.hpGauge != HpGauges.front() && o.hpGauge != HpGaugeKind::Legacy;
    if (const auto *gauge = FindHpGauge(o.hpGauge); gauge && chosen)
        tiles.push_back({"hpGauge", {}, std::wstring(texts_->Get(std::string("HpGauge.") + std::string(gauge->name))),
                         {option("hpGauge")}, Brand, White, text("Result.hp")});

    // Rows of up to eight tiles fit the 448-wide middle of the centre column; each row is centred.
    constexpr float tileWidth = 46, tileHeight = 50, gap = 6, top = 525, iconSize = 24, captionSize = 11;
    const float centerX = columns_.centerX + columns_.sideWidth * 0.5F;
    const float rowLimit = std::min(448.0F, columns_.sideWidth);
    const auto perRow = std::max<std::size_t>(1, static_cast<std::size_t>((rowLimit + gap) / (tileWidth + gap)));
    for (std::size_t first = 0; first < tiles.size(); first += perRow)
    {
        const auto count = std::min(perRow, tiles.size() - first);
        const float rowWidth = static_cast<float>(count) * (tileWidth + gap) - gap;
        const float y = top + static_cast<float>(first / perRow) * (tileHeight + gap);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto &tile = tiles[first + i];
            const float x = centerX - rowWidth * 0.5F + static_cast<float>(i) * (tileWidth + gap);
            auto &plate = Image(root, {x, y, tileWidth, tileHeight}, images_.options.tile.Get(),
                                "Result.Option." + tile.key, tile.fill);
            Hint(plate, tile.hint);
            if (tile.icon)
                Image(root, {x + (tileWidth - iconSize) * 0.5F, y + 7, iconSize, iconSize}, tile.icon, "Result.OptionIcon",
                      tile.ink);
            else
                NumberLabel(root, {x, y + 7, tileWidth, iconSize}, tile.glyph, {18, 800, tile.ink, TextAlignment::Center});
            // A long value shrinks to stay inside its tile.
            const float width = std::max(EstimateNumberWidth(tile.caption, captionSize), 1.0F);
            const float size = std::min(captionSize, captionSize * (tileWidth - 6) / width);
            auto &caption = NumberLabel(root, {x, y + 34, tileWidth, 13}, tile.caption, {size, 800, tile.ink, TextAlignment::Center});
            caption.SetName("Result.OptionValue." + tile.key);
        }
    }
}

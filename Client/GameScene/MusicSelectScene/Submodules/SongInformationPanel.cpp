#include "SongInformationPanel.h"
#include "DifficultyHint.h"
#include "JudgementWindowHint.h"
#include "Presentation/SkinVisualComponent.h"
#include "SongBackgroundPreview.h"
#include "SongSelectLayout.h"
#include "SongSelectionText.h"
#include "Presentation/DisplayText.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

using namespace PhantomCore;

using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;
    using NodeRef = std::reference_wrapper<Visual2DNode>;

    constexpr std::array<const char *, SongInformationPanel::StatCount> StatNames{"BPM", "Length", "Notes",
                                                                                  "JudgeLevel", "Mode"};
    constexpr std::size_t BpmStat = 0, JudgeLevelStat = 3;
    // The upper row holds three figures and the lower one the rest; each row's cells share the table's width.
    constexpr std::size_t UpperStats = 3, LowerStats = SongInformationPanel::StatCount - UpperStats;
    // The first two rules close the table; the others divide it.
    constexpr std::size_t OuterRules = 2;
    constexpr float ArtistSize = 15.0F, TitleSize = 30.0F, CreatorSize = 14.0F, PatternNameSize = 15.0F;
    constexpr float ArtistHeight = 22.0F, TitleHeight = 36.0F, CreatorHeight = 20.0F;
    constexpr float BadgeWidth = 40.0F, BadgeHeight = 22.0F;
    // Before a name is measured, Latin capitals and digits are taken this wide (Nunito Black is about 0.6 to 0.75 em),
    // so the first frame of a new name does not cut it; the measurement a frame later narrows the block to it.
    constexpr float BoldCapitalEm = 0.72F;

    Visual2DNode &CreateColumn(Visual2DNode &board, SongBackgroundPreview &artwork)
    {
        auto &panel = board.CreateChild("SongInformation");
        panel.SetBounds(TopLeft(CalculateFrame(layout::CanvasSize.width).detail, layout::CanvasSize.height));
        auto &jacket = CreatePanel(panel, {}, "BackgroundPreview");
        ApplyFlatStyle(jacket, {0.765F, 0.906F, 0.980F, 1.0F});
        auto &jacketImage = CreateSprite(jacket, {}, {}, "PreviewImage");
        jacketImage.SetVisible(false);
        artwork.BindPreview(jacket, jacketImage);
        return panel;
    }

    Visual2DNode &CreateNameIcon(Visual2DNode &panel, const ImageHandle image, const char *name)
    {
        auto &icon = CreateSprite(panel, {}, image, name);
        RequireComponent<SpriteVisualComponent>(icon).SetTint(theme::NameIcon);
        return icon;
    }

    Visual2DNode &CreateSkinPanel(Visual2DNode &parent, const SongSelectUi &ui, const char *name,
                                  const std::string_view key, const Color fallback)
    {
        auto &panel = CreatePanel(parent, {}, name);
        ApplySkinPart(panel, *ui.visuals, *ui.skin, key, fallback);
        return panel;
    }

    Visual2DNode &CreateRule(Visual2DNode &panel, const std::size_t index)
    {
        auto &rule = CreateSprite(panel, {}, {}, "Detail.Rule." + std::to_string(index));
        ApplyFlatStyle(rule, index < OuterRules ? theme::RuleStrong : theme::Rule);
        return rule;
    }

    template <std::size_t... Index>
    std::array<NodeRef, sizeof...(Index)> CreateRules(Visual2DNode &panel, std::index_sequence<Index...>)
    {
        return {CreateRule(panel, Index)...};
    }

    void TakePointer(Visual2DNode &node)
    {
        node.AddComponent<RectangleCollider2DComponent>();
        node.AddComponent<PointerReceiverComponent>();
    }

    [[nodiscard]] std::wstring DurationText(const SongCatalogPattern &pattern)
    {
        // The last note decides a song's length, not its background sound (user decision 12-03).
        if (!pattern.chartEndSeconds)
            return std::wstring(display_text::NoValue);
        return display_text::MinutesSeconds(static_cast<std::int64_t>(*pattern.chartEndSeconds));
    }

    // The range of the valid timing sections (one value without BPM changes), or empty when it is unknown.
    [[nodiscard]] std::wstring BpmRangeText(const SongCatalogPattern &pattern)
    {
        if (!pattern.bpmRange)
            return {};
        const auto [lowest, highest] = *pattern.bpmRange;
        return lowest == highest ? BpmText(lowest) : BpmText(lowest) + L"–" + BpmText(highest);
    }
} // namespace

std::array<SongInformationPanel::Stat, SongInformationPanel::StatCount> SongInformationPanel::CreateStats(
    const UiFonts &fonts, Visual2DNode &panel)
{
    const auto stat = [&](const std::size_t index) {
        const std::string name = std::string("Detail.") + StatNames[index];
        return Stat{CreateCaption(fonts, panel, {}, L"", 13.0F, 700, theme::InkSoft, name + ".Caption",
                                  TextAlignment::Center),
                    CreateNumber(fonts, panel, {}, L"", 26.0F, 800, theme::Ink, name + ".Value",
                                 TextAlignment::Center)};
    };
    return [&]<std::size_t... Index>(std::index_sequence<Index...>) {
        return std::array<Stat, StatCount>{stat(Index)...};
    }(std::make_index_sequence<StatCount>{});
}

SongInformationPanel::SongInformationPanel(Visual2DNode &board, const SongSelectUi &ui, SongBackgroundPreview &artwork)
    : ui_(ui), artwork_(artwork), artistImage_(LeaseSkinImage(*ui.visuals, *ui.skin, Common(*ui.skin, L"Icons.music"))),
      creatorImage_(LeaseSkinImage(*ui.visuals, *ui.skin, Common(*ui.skin, L"Icons.pencil"))),
      panel_(CreateColumn(board, artwork)),
      artistLabel_(CreateCaption(ui.theme->Fonts(), *panel_, {}, L"", ArtistSize, 700, theme::InkSoft, "SelectedArtist",
                                 TextAlignment::Center)),
      artistIcon_(CreateNameIcon(*panel_, artistImage_.Get(), "ArtistIcon")),
      songLabel_(CreateCaption(ui.theme->Fonts(), *panel_, {}, L"", TitleSize, 900, theme::Ink, "SelectedSong",
                               TextAlignment::Center)),
      creatorLabel_(CreateCaption(ui.theme->Fonts(), *panel_, {}, L"", CreatorSize, 700, theme::Ink, "SelectedCreator",
                                  TextAlignment::Center)),
      creatorIcon_(CreateNameIcon(*panel_, creatorImage_.Get(), "CreatorIcon")),
      difficultyBlock_(CreateSkinPanel(*panel_, ui, "DifficultyInformation", "Detail.DifficultyBlock", theme::Brand)),
      patternLabel_(CreateCaption(ui.theme->Fonts(), *difficultyBlock_, {}, L"", PatternNameSize, 900, PureWhite,
                                  "SelectedDifficulty")),
      levelBadge_(CreateSkinPanel(*difficultyBlock_, ui, "LevelBadge", "Detail.LevelBadge", theme::Sun)),
      // The value comes from the catalog; a chart without a calculated difficulty shows a dash.
      levelValue_(CreateNumber(ui.theme->Fonts(), *levelBadge_, {0.0F, 0.0F, BadgeWidth, BadgeHeight},
                  std::wstring(display_text::NoValue), 14.0F, 800,
                               theme::BrandDeep, "SelectedLevel", TextAlignment::Center)),
      statRules_(CreateRules(*panel_, std::make_index_sequence<std::tuple_size_v<decltype(statRules_)>>{})),
      stats_(CreateStats(ui.theme->Fonts(), *panel_))
{
    // The name lines take the pointer so their tooltips can list every name, and two figure cells do too: resting on
    // Base BPM shows the chart's BPM range, on JudgeLevel its judgement windows.
    for (Visual2DNode *node : {artistLabel_.Get(), songLabel_.Get(), creatorLabel_.Get()})
        TakePointer(*node);
    for (const std::size_t hinted : {BpmStat, JudgeLevelStat})
    {
        TakePointer(*stats_[hinted].caption);
        TakePointer(*stats_[hinted].value);
    }
    // The difficulty shows the numbers of the other goals.
    TakePointer(*levelValue_);
    // The block narrows and widens with the chart name; its slanted ends keep their angle.
    RequireComponent<SkinVisualComponent>(*difficultyBlock_).KeepEnds(layout::DifficultyBlockEndShare);
}

void SongInformationPanel::SetBounds(const Rect bounds)
{
    panel_->SetBounds(bounds);
    Layout();
}

void SongInformationPanel::RefreshTexts()
{
    const auto &texts = *ui_.texts;
    const std::array<std::wstring, StatCount> captions{std::wstring(texts.Get("MusicSelect.baseBpmLabel")),
                                                       std::wstring(texts.Get("MusicSelect.durationLabel")),
                                                       std::wstring(texts.Get("MusicSelect.notesLabel")),
                                                       std::wstring(texts.Get("MusicSelect.judgeLevelLabel")),
                                                       std::wstring(texts.Get("MusicSelect.modeLabel"))};
    for (std::size_t i = 0; i < captions.size(); ++i)
        SetCaption(ui_.theme->Fonts(), *stats_[i].caption, captions[i]);
}

void SongInformationPanel::Show(const SongCatalogEntry *song, const SongTexts *texts, const SongCatalogPattern *pattern,
                                const TextNotation notation)
{
    if (song == nullptr || texts == nullptr)
        ClearSong();
    else
        ShowSong(*song, *texts);
    if (pattern == nullptr)
    {
        ClearPattern();
        return;
    }
    ShowPattern(*pattern, notation);
    ShowStats(*pattern);
    Layout();
}

void SongInformationPanel::ShowSong(const SongCatalogEntry &song, const SongTexts &texts)
{
    // One notation is shown; the tooltips list every notation and search covers them all.
    SetCaption(ui_.theme->Fonts(), *songLabel_, texts.title);
    SetCaption(ui_.theme->Fonts(), *artistLabel_, texts.artist);
    artistIcon_->SetVisible(!texts.artist.empty());
    ui_.tooltip->Set(*songLabel_, {AllNames(song.music.names, song.music.romanizedName)});
    ui_.tooltip->Set(*artistLabel_, {AllNames(song.music.artists, song.music.romanizedArtist)});
}

void SongInformationPanel::ClearSong()
{
    SetCaption(ui_.theme->Fonts(), *songLabel_, L"");
    SetCaption(ui_.theme->Fonts(), *artistLabel_, L"");
    ui_.tooltip->Set(*songLabel_, {});
    ui_.tooltip->Set(*artistLabel_, {});
    artistIcon_->SetVisible(false);
}

void SongInformationPanel::ShowPattern(const SongCatalogPattern &pattern, const TextNotation notation)
{
    difficultyBlock_->SetVisible(true);
    SetCaption(ui_.theme->Fonts(), *patternLabel_, PatternName(pattern, notation));
    RefreshDifficulty(pattern);
    const std::wstring creator = MakerName(pattern, notation);
    SetCaption(ui_.theme->Fonts(), *creatorLabel_, creator);
    ui_.tooltip->Set(*creatorLabel_, {AllMakers(pattern, notation)});
    creatorIcon_->SetVisible(!creator.empty());
}

void SongInformationPanel::RefreshDifficulty(const SongCatalogPattern &pattern)
{
    RequireComponent<TextVisualComponent>(*levelValue_).SetText(display_text::Difficulty(pattern.calculatedDifficulty));
    ui_.tooltip->Set(*levelBadge_, DifficultyHint(pattern, *ui_.texts));
}

void SongInformationPanel::ClearPattern()
{
    ui_.tooltip->Set(*levelBadge_, {});
    difficultyBlock_->SetVisible(false);
    SetCaption(ui_.theme->Fonts(), *patternLabel_, L"");
    SetCaption(ui_.theme->Fonts(), *creatorLabel_, L"");
    ui_.tooltip->Set(*creatorLabel_, {});
    creatorIcon_->SetVisible(false);
    SetStatHint(BpmStat, {});
    SetStatHint(JudgeLevelStat, {});
    for (const auto &stat : stats_)
    {
        RequireComponent<TextVisualComponent>(*stat.value).SetText(L"");
        stat.caption->SetVisible(false);
    }
    for (Visual2DNode &rule : statRules_)
        rule.SetVisible(false);
}

void SongInformationPanel::SetStatHint(const std::size_t stat, const TooltipContent &hint)
{
    ui_.tooltip->Set(*stats_[stat].caption, hint);
    ui_.tooltip->Set(*stats_[stat].value, hint);
}

void SongInformationPanel::ShowStats(const SongCatalogPattern &pattern)
{
    // The cell shows the YMP Base BPM, the speed Accelerate BPM and BPM scroll speed divide by; the range of the
    // timing sections is its tooltip.
    const bool knownBase = std::isfinite(pattern.pattern.baseBpm) && pattern.pattern.baseBpm > 0;
    const auto range = BpmRangeText(pattern);
    SetStatHint(BpmStat, range.empty() ? TooltipContent{}
                                       : TooltipContent{ui_.texts->Format("MusicSelect.bpmRangeFormat", range)});
    SetStatHint(JudgeLevelStat, JudgementWindowHint(pattern.pattern.judgementLevel,
                                                    ui_.texts->Get(display_text::MillisecondsSuffixKey)));
    const std::array<std::wstring, StatCount> values{
        knownBase ? BpmText(pattern.pattern.baseBpm) : std::wstring(display_text::NoValue),
        DurationText(pattern),
        pattern.noteCount ? std::to_wstring(*pattern.noteCount) : std::wstring(display_text::NoValue),
        std::format(L"{:.2f}", pattern.pattern.judgementLevel.Value()),
        pattern.pattern.mode.empty() ? std::wstring(display_text::NoValue) : DecodeDisplayText(pattern.pattern.mode)};
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        stats_[i].caption->SetVisible(true);
        RequireComponent<TextVisualComponent>(*stats_[i].value).SetText(values[i]);
    }
    for (Visual2DNode &rule : statRules_)
        rule.SetVisible(true);
}

void SongInformationPanel::FitMeasuredText()
{
    if (MeasureCaptions() != laidOut_)
        Layout();
}

SongInformationPanel::CaptionWidths SongInformationPanel::MeasureCaptions() const noexcept
{
    // Every name label is made with its text (CreateCaption); one without would have nothing to make room for.
    const auto width = [](const Visual2DNode &label) {
        const auto *text = label.GetComponent<TextVisualComponent>();
        return text != nullptr ? CaptionWidth(*text, BoldCapitalEm) : 0.0F;
    };
    return {width(*artistLabel_), width(*songLabel_), width(*creatorLabel_), width(*patternLabel_)};
}

void SongInformationPanel::Layout()
{
    // Jacket, names and figures share one vertical axis through the middle of the column.
    laidOut_ = MeasureCaptions();
    const Size panel = panel_->NodeSize();
    const float center = panel.width * 0.5F;
    const float textWidth = std::max(panel.width - 32.0F, 1.0F);
    artwork_->LayoutPreview(TopLeft(
        {center - layout::JacketSize * 0.5F, layout::JacketTop, layout::JacketSize, layout::JacketSize}, panel.height));
    LayoutNames(center, textWidth, panel.height);
    LayoutDifficulty(center, textWidth, panel.height);
    LayoutStats(center, panel.height);
}

void SongInformationPanel::LayoutNames(const float center, const float textWidth, const float panelHeight)
{
    const auto row = [&](const float top, const float rowHeight) {
        return TopLeft({center - textWidth * 0.5F, top, textWidth, rowHeight}, panelHeight);
    };
    artistLabel_->SetBounds(row(layout::ArtistTop, ArtistHeight));
    songLabel_->SetBounds(row(layout::TitleTop, TitleHeight));
    songLabel_->SetClipRect({0.0F, 0.0F, textWidth, TitleHeight});
    creatorLabel_->SetBounds(row(layout::CreatorTop, CreatorHeight));

    // The note and the quill sit right before the centred artist and creator names; each name line
    // takes the pointer over its text (and icon) for the all-names tooltip.
    const float artistWidth = std::min(laidOut_.artist, textWidth);
    const float titleWidth = std::min(laidOut_.title, textWidth);
    const float creatorWidth = std::min(laidOut_.creator, textWidth);
    constexpr float iconLead = layout::NameIconGap + layout::NameIconSize;
    const auto placeIcon = [&](Visual2DNode &icon, const float width, const float top) {
        icon.SetBounds(TopLeft({center - width * 0.5F - iconLead, top, layout::NameIconSize, layout::NameIconSize},
                               panelHeight));
    };
    placeIcon(*artistIcon_, artistWidth, layout::ArtistTop + 3.0F);
    placeIcon(*creatorIcon_, creatorWidth, layout::CreatorTop + 2.0F);
    const auto hoverArea = [&](Visual2DNode &label, const float width, const float lead, const float height) {
        RequireComponent<RectangleCollider2DComponent>(label).SetLocalBounds(
            {(textWidth - width) * 0.5F - lead, 0.0F, width + lead, height});
    };
    hoverArea(*artistLabel_, artistWidth, iconLead, ArtistHeight);
    hoverArea(*songLabel_, titleWidth, 0.0F, TitleHeight);
    hoverArea(*creatorLabel_, creatorWidth, iconLead, CreatorHeight);
}

void SongInformationPanel::LayoutDifficulty(const float center, const float textWidth, const float panelHeight)
{
    // The block grows with the chart name up to DifficultyBlockMaxWidth and keeps the value badge at its right end;
    // a longer name is clipped at the label's edge. Until the renderer has measured the name it is estimated.
    constexpr float nameLeft = 16.0F, badgeGap = 8.0F, blockRight = 14.0F, nameSlack = 4.0F;
    const float nameWidth = laidOut_.pattern + nameSlack;
    const float blockWidth =
        std::clamp(nameLeft + nameWidth + badgeGap + BadgeWidth + blockRight, layout::DifficultyBlock.width,
                   std::min(layout::DifficultyBlockMaxWidth, textWidth));
    const float blockHeight = layout::DifficultyBlock.height;
    difficultyBlock_->SetBounds(
        TopLeft({center - blockWidth * 0.5F, layout::DifficultyBlockTop, blockWidth, blockHeight}, panelHeight));
    const float labelWidth = std::max(blockWidth - nameLeft - badgeGap - BadgeWidth - blockRight, 1.0F);
    patternLabel_->SetBounds({nameLeft, 0.0F, labelWidth, blockHeight});
    patternLabel_->SetClipRect({0.0F, 0.0F, labelWidth, blockHeight});
    levelBadge_->SetBounds(
        {blockWidth - blockRight - BadgeWidth, (blockHeight - BadgeHeight) * 0.5F, BadgeWidth, BadgeHeight});
    levelValue_->SetBounds({0.0F, 0.0F, BadgeWidth, BadgeHeight});
}

void SongInformationPanel::LayoutStats(const float center, const float panelHeight)
{
    constexpr float tableWidth = layout::StatTableWidth;
    constexpr float upperWidth = tableWidth / static_cast<float>(UpperStats);
    constexpr float lowerWidth = tableWidth / static_cast<float>(LowerStats);
    constexpr float tableBottom = layout::StatTableTop + layout::StatTableHeight;
    constexpr float upperHeight = layout::StatRowRule - layout::StatTableTop, lowerHeight = tableBottom - layout::StatRowRule;
    const float gridLeft = center - tableWidth * 0.5F;
    const std::array<Rect, std::tuple_size_v<decltype(statRules_)>> rules{
        Rect{gridLeft, layout::StatTableTop, tableWidth, 1.0F},
        Rect{gridLeft, tableBottom - 1.0F, tableWidth, 1.0F},
        Rect{gridLeft, layout::StatRowRule, tableWidth, 1.0F},
        Rect{gridLeft + upperWidth, layout::StatTableTop, 1.0F, upperHeight},
        Rect{gridLeft + upperWidth * 2.0F, layout::StatTableTop, 1.0F, upperHeight},
        Rect{gridLeft + lowerWidth, layout::StatRowRule, 1.0F, lowerHeight}};
    for (std::size_t i = 0; i < rules.size(); ++i)
        statRules_[i].get().SetBounds(TopLeft(rules[i], panelHeight));
    for (std::size_t i = 0; i < stats_.size(); ++i)
    {
        const bool upper = i < UpperStats;
        const float width = upper ? upperWidth : lowerWidth;
        const float x = gridLeft + width * static_cast<float>(upper ? i : i - UpperStats);
        const float top = upper ? layout::StatTop : layout::StatTop + layout::StatPitch;
        stats_[i].caption->SetBounds(TopLeft({x, top, width, 18.0F}, panelHeight));
        stats_[i].value->SetBounds(TopLeft({x, top + 18.0F, width, 30.0F}, panelHeight));
    }
}

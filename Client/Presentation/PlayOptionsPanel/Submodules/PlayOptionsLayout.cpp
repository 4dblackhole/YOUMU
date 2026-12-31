#include "Presentation/PlayOptionsPanel.h"
#include "Presentation/UiKit.h"
#include <algorithm>
#include <array>
#include <utility>

using namespace PhantomCore;
using namespace ui_modal;

// Body geometry of the play options design (proposals/play-options C): a 112 wide navigation, a rule, then two 282
// wide columns of cards 16 apart. Spacing runs on a grid of 8: cards 12 apart, 12/14 inside, lines 10 apart.
namespace
{
    constexpr float BodyHeight = 244, BodyWidth = 712;
    constexpr float NavWidth = 112, NavTabHeight = 36, NavGap = 8, NavIcon = 18, NavPadding = 10;
    constexpr float ContentLeft = NavWidth + 20, ColumnGap = 16;
    constexpr float ColumnWidth = (BodyWidth - ContentLeft - ColumnGap) / 2;
    constexpr float CardPadX = 14, CardPadY = 12, CardLineGap = 10, CardGap = 12;
    constexpr float TitleHeight = 24, ControlHeight = 28, IconSize = 18, IconGap = 8;
    constexpr float SwitchWidth = 40, SwitchHeight = 24, InlineGap = 10, ToggleGap = 16;
    constexpr float ExportWidth = 124; // The button's text and the progress that takes its place.
    // A card of one line (its name and its control), and of a title line over one or two lines of controls.
    constexpr float LineCard = CardPadY * 2 + ControlHeight;
    constexpr float TitleCard = CardPadY * 2 + TitleHeight + CardLineGap + ControlHeight;
    constexpr float PitchCard = TitleCard + CardLineGap + SwitchHeight;
    static_assert(TitleCard + CardGap + PitchCard <= BodyHeight, "The speed cards fit the body.");
    static_assert(LineCard * 4 + CardGap * 3 <= BodyHeight, "The General right column fits the body.");

    [[nodiscard]] constexpr float ColumnLeft(const std::size_t column) noexcept
    {
        return ContentLeft + (ColumnWidth + ColumnGap) * static_cast<float>(column);
    }
    [[nodiscard]] float LabelWidth(const Visual2DNode &label, const float size)
    {
        return EstimateWidth(label.GetComponent<TextVisualComponent>()->Text(), size) + 4;
    }
} // namespace

void PlayOptionsPanel::SetViewport(const std::uint32_t height)
{
    height_ = height;
    Layout();
}

void PlayOptionsPanel::PlaceCard(const CardNodes &card, const Rect bounds, const bool shown)
{
    card.fill->SetVisible(shown);
    for (const auto &edge : card.edges)
        edge->SetVisible(shown);
    card.icon->SetVisible(shown);
    card.name->SetVisible(shown);
    if (!shown)
        return;
    Place(*card.fill, bounds, BodyHeight);
    Place(*card.edges[0], {bounds.x, bounds.y, bounds.width, 1}, BodyHeight);
    Place(*card.edges[1], {bounds.x, bounds.y + bounds.height - 1, bounds.width, 1}, BodyHeight);
    Place(*card.edges[2], {bounds.x, bounds.y, 1, bounds.height}, BodyHeight);
    Place(*card.edges[3], {bounds.x + bounds.width - 1, bounds.y, 1, bounds.height}, BodyHeight);
    PlaceTitle(card, bounds, shown);
}

void PlayOptionsPanel::PlaceTitle(const CardNodes &card, const Rect bounds, const bool shown)
{
    if (!shown)
        return;
    // A one-line card centres its line; a titled card puts the title at the top.
    const bool line = bounds.height <= LineCard;
    const float lineTop = bounds.y + CardPadY + (line ? (ControlHeight - TitleHeight) / 2 : 0);
    Place(*card.icon, {bounds.x + CardPadX, lineTop + (TitleHeight - IconSize) / 2, IconSize, IconSize}, BodyHeight);
    const float nameLeft = bounds.x + CardPadX + IconSize + IconGap;
    Place(*card.name, {nameLeft, lineTop, bounds.x + bounds.width - CardPadX - nameLeft, TitleHeight}, BodyHeight);
}

void PlayOptionsPanel::PlaceSwitchRow(const Flag flag, const Rect bounds, const float labelWidth, const bool shown)
{
    auto &row = flags_[flag];
    row.row->SetVisible(shown);
    if (!shown)
        return;
    Place(*row.row, bounds, BodyHeight);
    // The name from the left and the switch at the right end, both centred in the row.
    row.label->SetBounds({0, 0, labelWidth, bounds.height});
    row.toggle->SetBounds({bounds.width - SwitchWidth, (bounds.height - SwitchHeight) / 2, SwitchWidth, SwitchHeight});
}

void PlayOptionsPanel::PlaceBox(const Box box, const Rect bounds, const bool shown)
{
    boxes_[box]->SetVisible(shown);
    boxLines_[box]->SetVisible(shown);
    if (!shown)
        return;
    Place(*boxes_[box], bounds, BodyHeight);
    // The line under the box itself, not under its unit.
    Place(*boxLines_[box], {bounds.x, bounds.y + bounds.height - 2, BoxWidth, 2}, BodyHeight);
}

void PlayOptionsPanel::LayoutNavigation()
{
    for (std::size_t i = 0; i < navTabs_.size(); ++i)
    {
        const bool chosen = (i == 0) == (pane_ == Pane::General);
        auto &tab = *navTabs_[i];
        Place(tab, {0, (NavTabHeight + NavGap) * static_cast<float>(i), NavWidth - NavPadding, NavTabHeight},
              BodyHeight);
        // The chosen tab is a cobalt face; the other shows through the panel until the pointer is over it.
        const Color face = chosen ? ui_colors::theme::Brand : Color{1, 1, 1, 0};
        tab.GetComponent<SpriteVisualComponent>()->SetStyle(
            {face, chosen ? face : ui_colors::Faded(ui_colors::White, .6F), chosen ? face : ui_colors::theme::PalePressed, face});
        const Color ink = chosen ? ui_colors::White : Ink;
        navLabels_[i]->GetComponent<TextVisualComponent>()->SetTextColor(ink);
        navIcons_[i]->GetComponent<SpriteVisualComponent>()->SetTint(ink);
        navIcons_[i]->SetBounds({NavPadding, (NavTabHeight - NavIcon) / 2, NavIcon, NavIcon});
        navLabels_[i]->SetBounds({NavPadding + NavIcon + IconGap, 0, NavWidth - NavPadding * 2 - NavIcon - IconGap,
                                  NavTabHeight});
    }
    Place(*navRule_, {NavWidth, 0, 1, BodyHeight}, BodyHeight);
}

void PlayOptionsPanel::LayoutGeneral(const bool shown)
{
    constexpr float left = ColumnLeft(0), right = ColumnLeft(1), inner = ColumnWidth - CardPadX * 2;
    // Overall Speed and Accelerate: title with the BPM / x tabs at its right, then the box and the other unit's value.
    const float unitWidth = UnitTabWidths[0] + UnitTabGap + UnitTabWidths[1];
    const std::array<float, 2> tops{0, TitleCard + CardGap};
    const std::array<float, 2> heights{TitleCard, PitchCard};
    for (std::size_t i = 0; i < unitTabs_.size(); ++i)
    {
        const auto box = static_cast<Box>(i);
        const Rect card{left, tops[i], ColumnWidth, heights[i]};
        PlaceCard(cards_[i == 0 ? SpeedCard : RateCard], card, shown);
        unitTabs_[i]->SetVisible(shown);
        alternates_[i]->SetVisible(shown);
        PlaceBox(box, {left + CardPadX, tops[i] + CardPadY + TitleHeight + CardLineGap, BoxWidth, ControlHeight},
                 shown);
        if (!shown)
            continue;
        Place(*unitTabs_[i], {left + ColumnWidth - CardPadX - unitWidth, tops[i] + CardPadY - 2, unitWidth, 28},
              BodyHeight);
        ui_kit::TabsOf(*unitTabs_[i]).SetChosen(UnitOf(box) == PlayOptions::ScrollUnit::Bpm ? 0 : 1);
        // Without a chart's base BPM the unit cannot be converted, so its tabs wait.
        unitTabs_[i]->SetEnabled(subject_.baseBpm.has_value());
        const float valueTop = tops[i] + CardPadY + TitleHeight + CardLineGap;
        Place(*alternates_[i], {left + CardPadX + BoxWidth + InlineGap, valueTop, 90, ControlHeight}, BodyHeight);
    }
    // NSV at the right end of the speed's value line.
    const float nsvWidth = LabelWidth(*flags_[Nsv].label, 12);
    PlaceSwitchRow(Nsv, {left + ColumnWidth - CardPadX - nsvWidth - 8 - SwitchWidth,
                         CardPadY + TitleHeight + CardLineGap, nsvWidth + 8 + SwitchWidth, ControlHeight},
                   nsvWidth, shown);
    // Pitch: its name, then BGM and Hitsound at the right of Accelerate's last line.
    const float pitchTop = tops[1] + PitchCard - CardPadY - SwitchHeight;
    pitchLabel_->SetVisible(shown);
    float toggleRight = left + ColumnWidth - CardPadX;
    for (const Flag flag : {HitPitch, MusicPitch})
    {
        const float labelWidth = LabelWidth(*flags_[flag].label, 12);
        const float width = labelWidth + 8 + SwitchWidth;
        PlaceSwitchRow(flag, {toggleRight - width, pitchTop, width, SwitchHeight}, labelWidth, shown);
        toggleRight -= width + ToggleGap;
    }
    if (shown)
        Place(*pitchLabel_, {left + CardPadX, pitchTop, inner / 3, SwitchHeight}, BodyHeight);

    // JudgeLevel: name, switch, then its value (dim while the chart's own JudgeLevel stays).
    const float titleLeft = right + CardPadX + IconSize + IconGap;
    const float boxLeft = right + ColumnWidth - CardPadX - BoxWidth;
    PlaceCard(cards_[JudgeCard], {right, 0, ColumnWidth, LineCard}, shown);
    PlaceSwitchRow(OverrideJudge, {titleLeft, CardPadY, boxLeft - InlineGap - titleLeft, ControlHeight},
                   LabelWidth(*flags_[OverrideJudge].label, 14), shown);
    PlaceBox(Judge, {boxLeft, CardPadY, BoxWidth, ControlHeight}, shown);
    boxes_[Judge]->SetEnabled(overrideJudge_);
    // HP: name and the gauge with its clear criterion.
    const float hpTop = LineCard + CardGap;
    PlaceCard(cards_[HpCard], {right, hpTop, ColumnWidth, LineCard}, shown);
    gauge_->SetVisible(shown);
    const float gaugeLeft = titleLeft + LabelWidth(*cards_[HpCard].name, 14) + InlineGap;
    if (shown)
        Place(*gauge_, {gaugeLeft, hpTop + CardPadY, right + ColumnWidth - CardPadX - gaugeLeft, ControlHeight},
              BodyHeight);
    // Metronome and Auto: cards that are one switch.
    float top = hpTop + LineCard + CardGap;
    for (const auto &[card, flag] : {std::pair{MetronomeCard, Metronome}, std::pair{AutoPlayCard, AutoPlay}})
    {
        PlaceCard(cards_[card], {right, top, ColumnWidth, LineCard}, shown);
        PlaceSwitchRow(flag, {titleLeft, top + CardPadY, right + ColumnWidth - CardPadX - titleLeft, ControlHeight},
                       LabelWidth(*flags_[flag].label, 14), shown);
        top += LineCard + CardGap;
    }
    // The MP4 of the auto play beside its switch, in the last card.
    exportArea_->SetVisible(shown);
    const Rect button{right + ColumnWidth - CardPadX - SwitchWidth - InlineGap - ExportWidth,
                      top - CardGap - LineCard + CardPadY, ExportWidth, ControlHeight};
    Place(*exportArea_, button, BodyHeight);
    export_->SetBounds({0, 0, button.width, button.height});
    exportView_.SetBounds({0, 0, button.width, button.height});
}

void PlayOptionsPanel::LayoutMode(const bool shown)
{
    constexpr float left = ColumnLeft(0), right = ColumnLeft(1), inner = ColumnWidth - CardPadX * 2;
    // The mode's own options in the left column, one card each: name, then one tab per value.
    float top = 0;
    for (const auto &option : modeOptionCards_)
    {
        PlaceCard(option.card, {left, top, ColumnWidth, TitleCard}, shown);
        option.tabs->SetVisible(shown);
        auto &tabs = ui_kit::TabsOf(*option.tabs);
        const auto count = static_cast<float>(tabs.Tabs().size());
        if (shown && count > 0)
        {
            const float width = (inner - ModeTabGap * (count - 1)) / count;
            auto values = tabs.Tabs();
            const bool resized = std::ranges::any_of(values, [width](const Tab &tab) { return tab.width != width; });
            if (resized)
            {
                for (auto &tab : values)
                    tab.width = width;
                tabs.SetTabs(std::move(values));
            }
            Place(*option.tabs, {left + CardPadX, top + CardPadY + TitleHeight + CardLineGap, inner, ControlHeight},
                  BodyHeight);
            // The chosen value, or the default when none is chosen yet.
            const int chosen = ModeOptionValue(draft_.modeOptions, option.definition);
            tabs.SetChosen(static_cast<std::size_t>(chosen - option.definition.minimum));
        }
        top += TitleCard + CardGap;
    }
    // Mirror and Random in the right column: the note layout.
    const float titleLeft = right + CardPadX + IconSize + IconGap, titleWidth = right + ColumnWidth - CardPadX - titleLeft;
    PlaceCard(cards_[MirrorCard], {right, 0, ColumnWidth, LineCard}, shown);
    PlaceSwitchRow(Mirror, {titleLeft, CardPadY, titleWidth, ControlHeight}, LabelWidth(*flags_[Mirror].label, 14),
                   shown);
    const float randomTop = LineCard + CardGap;
    PlaceCard(cards_[RandomCard], {right, randomTop, ColumnWidth, TitleCard}, shown);
    PlaceSwitchRow(Random, {titleLeft, randomTop + CardPadY, titleWidth, TitleHeight},
                   LabelWidth(*flags_[Random].label, 14), shown);
    // The attempt probability and the seed: dim while Random is off (they keep their values); a refused seed stays
    // in reach so it can be repaired without turning Random on.
    const float valueTop = randomTop + CardPadY + TitleHeight + CardLineGap;
    PlaceBox(Probability, {right + CardPadX, valueTop, BoxWidth + 24, ControlHeight}, shown);
    boxes_[Probability]->SetEnabled(draft_.random.enabled);
    seedLabel_->SetVisible(shown);
    seed_->SetVisible(shown);
    if (!shown)
        return;
    constexpr float seedWidth = 112;
    const float seedLeft = right + ColumnWidth - CardPadX - seedWidth;
    const float seedLabelWidth = LabelWidth(*seedLabel_, 12);
    Place(*seedLabel_, {seedLeft - InlineGap - seedLabelWidth, valueTop, seedLabelWidth, ControlHeight}, BodyHeight);
    PlaceField(*seed_, {seedLeft, valueTop, seedWidth, ControlHeight}, BodyHeight);
    StyleField(*seed_, SeedReachable());
}

void PlayOptionsPanel::Layout()
{
    if (height_ == 0)
        return;
    ++revision_;
    modal_.Layout(BodyHeight);
    LayoutNavigation();
    LayoutGeneral(pane_ == Pane::General);
    LayoutMode(pane_ == Pane::Mode);
}

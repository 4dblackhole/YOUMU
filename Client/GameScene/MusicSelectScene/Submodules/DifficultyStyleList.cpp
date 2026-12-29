#include "DifficultyStyleList.h"
#include "Presentation/DisplayText.h"
#include "Presentation/UiKit.h"
#include "SongSelectLayout.h"
#include <algorithm>
#include <utility>

using namespace PhantomCore;
using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;
    constexpr float RowHeight = 22, CaptionHeight = 16;
    constexpr float NameLeft = 14, NameWidth = 200, MarkWidth = 5;
    // The values stand to the left of these places from the row's left edge.
    constexpr std::array<float, DifficultyStyleList::ValueCount> ValueRight{282, 344, 406};
    constexpr float ValueWidth = 66;
    constexpr float NameSize = 13, CaptionSize = 12, ValueSize = 15, TotalSize = 17;
    constexpr std::size_t Total = DifficultyStyleList::ValueCount - 1;
    constexpr auto RowFill = ui_colors::Rgb(0xFFFFFF, .74F), RowHover = ui_colors::Rgb(0xFFFFFF);
    constexpr std::array CaptionKeys{"Difficulty.physical", "Difficulty.reading", "Difficulty.total"};
} // namespace

DifficultyStyleList::DifficultyStyleList(const UiTheme &theme, Visual2DNode &body)
    : theme_(theme), body_(body),
      view_(ui_kit::ScrollView(body, {}, ScrollAxis::Vertical, RowPitch, "Difficulty.Styles")),
      scrollbar_(ui_kit::Scrollbar(theme, *view_, {}, "Difficulty.StylesScroll"))
{
    for (std::size_t i = 0; i < captions_.size(); ++i)
        captions_[i] = CreateCaption(theme_->Fonts(), body, {}, L"", CaptionSize, 600, theme::Caption,
                                     std::string(CaptionKeys[i]), TextAlignment::Trailing);
}

void DifficultyStyleList::RefreshTexts(const TextCatalog &texts)
{
    for (std::size_t i = 0; i < captions_.size(); ++i)
        SetCaption(theme_->Fonts(), *captions_[i], std::wstring(texts.Get(CaptionKeys[i])));
}

void DifficultyStyleList::Layout(const Rect area)
{
    const float height = body_->NodeSize().height;
    for (std::size_t i = 0; i < captions_.size(); ++i)
        captions_[i]->SetBounds(
            TopLeft({area.x + ValueRight[i] - ValueWidth, area.y, ValueWidth, CaptionHeight}, height));
    const float viewHeight = area.height - HeadHeight;
    view_->SetBounds(TopLeft({area.x, area.y + HeadHeight, area.width, viewHeight}, height));
    const float thickness = theme_->Scrollbar(ScrollAxis::Vertical).thickness;
    scrollbar_->SetBounds({area.width - thickness, 0, thickness, viewHeight});
    for (std::size_t index = 0; index < rows_.size(); ++index)
        PlaceRow(rows_[index], index);
}

void DifficultyStyleList::AddRow()
{
    auto &row = CreateButton(ui_kit::View(*view_).Content(), {0, 0, view_->NodeSize().width, RowHeight}, L"",
                             "Difficulty.Style");
    RowNodes nodes;
    nodes.row = row;
    nodes.mark = CreatePanel(row, {0, 0, MarkWidth, RowHeight}, "Mark");
    ApplyFlatStyle(*nodes.mark, theme::Sun);
    nodes.name = CreateCaption(theme_->Fonts(), row, {NameLeft, 0, NameWidth, RowHeight}, L"", NameSize, 700,
                               theme::Ink, "Name");
    for (std::size_t i = 0; i < nodes.values.size(); ++i)
        nodes.values[i] = CreateNumber(theme_->Fonts(), row, {ValueRight[i] - ValueWidth, 0, ValueWidth, RowHeight}, L"",
                                       i == Total ? TotalSize : ValueSize, i == Total ? 800 : 700, theme::Ink,
                                       std::string(CaptionKeys[i]), TextAlignment::Trailing);
    rows_.push_back(std::move(nodes));
}

void DifficultyStyleList::PlaceRow(const RowNodes &nodes, const std::size_t index)
{
    const auto view = view_->NodeSize();
    const float top = RowPitch * static_cast<float>(index);
    nodes.row->SetBounds({0, view.height - top - RowHeight, view.width - theme_->Scrollbar(ScrollAxis::Vertical).thickness,
                          RowHeight});
}

void DifficultyStyleList::PaintRow(const RowNodes &nodes, const bool chosen)
{
    VisualStyle style{};
    style.normal = style.disabled = chosen ? theme::Brand : RowFill;
    style.hovered = style.pressed = chosen ? theme::Brand : RowHover;
    RequireComponent<SpriteVisualComponent>(*nodes.row).SetStyle(style);
    nodes.mark->SetVisible(chosen);
    RequireComponent<TextVisualComponent>(*nodes.name).SetTextColor(chosen ? ui_colors::White : theme::Ink);
    for (std::size_t i = 0; i < nodes.values.size(); ++i)
        RequireComponent<TextVisualComponent>(*nodes.values[i])
            .SetTextColor(chosen ? ui_colors::White : i == Total ? theme::Ink : theme::Caption);
}

void DifficultyStyleList::Show(const std::span<const Row> rows, const std::optional<std::size_t> chosen)
{
    while (rows_.size() < rows.size())
    {
        AddRow();
        PlaceRow(rows_.back(), rows_.size() - 1);
    }
    shown_ = rows.size();
    for (std::size_t index = 0; index < rows_.size(); ++index)
    {
        auto &nodes = rows_[index];
        nodes.row->SetVisible(index < shown_);
        if (index >= shown_)
            continue;
        const auto &row = rows[index];
        nodes.style = row.style;
        SetCaption(theme_->Fonts(), *nodes.name, row.name);
        for (std::size_t i = 0; i < nodes.values.size(); ++i)
            RequireComponent<TextVisualComponent>(*nodes.values[i]).SetText(display_text::Difficulty(row.values[i]));
        PaintRow(nodes, chosen == row.style);
    }
    ui_kit::View(*view_).SetContentLength(RowPitch * static_cast<float>(shown_));
}

void DifficultyStyleList::ScrollToTop()
{
    static_cast<void>(ui_kit::View(*view_).SetOffset(0));
}

std::uint64_t DifficultyStyleList::ScrollRevision() const
{
    return ui_kit::View(*view_).Revision();
}

std::optional<std::size_t> DifficultyStyleList::Clicked(const Action &action) const
{
    if (action.Type() != ActionType::Clicked)
        return std::nullopt;
    const auto shown = std::span(rows_).first(shown_);
    const auto found = std::ranges::find(shown, action.source, [](const RowNodes &nodes) { return nodes.row->Id(); });
    return found != shown.end() ? std::optional{found->style} : std::nullopt;
}

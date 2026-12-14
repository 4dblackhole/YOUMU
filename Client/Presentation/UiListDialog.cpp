#include "UiListDialog.h"
#include "Presentation/UiKit.h"
#include <algorithm>
#include <iterator>
#include <span>
#include <utility>

using namespace PhantomCore;
using namespace ui_modal;

namespace
{
    // A 560 wide modal. The body: the column captions, the rows' view (it scrolls past VisibleRows) and Add.
    constexpr float Width = 560, HeadHeight = 24, CaptionSize = 12, CaptionHeight = 16;
    constexpr float RowHeight = 40, VisibleRows = 6, ViewHeight = RowHeight * VisibleRows;
    constexpr float FieldHeight = 32, ColumnGap = 8, IconButtonSize = 32, IconSize = 18;
    constexpr float AddGap = 8, AddWidth = 88, AddHeight = 32;
    constexpr float ViewTop = HeadHeight, AddTop = ViewTop + ViewHeight + AddGap;
    constexpr float BodyHeight = AddTop + AddHeight;
    constexpr std::uint16_t CaptionWeight = 600;

    [[nodiscard]] ButtonStyle IconLook(const UiTheme &theme, const Color tint)
    {
        ButtonStyle look = theme.SecondaryButton();
        look.padding = (IconButtonSize - IconSize) / 2;
        look.iconSize = IconSize;
        look.iconTint = tint;
        return look;
    }
    void SetIconTint(Visual2DNode &button, const Color tint)
    {
        auto *look = button.GetComponent<ButtonStyleComponent>();
        if (look == nullptr)
            return;
        ButtonStyle style = look->Style();
        style.iconTint = tint;
        look->SetStyle(std::move(style));
    }
    [[nodiscard]] std::optional<NodeId> InputOf(const Visual2DNode &field)
    {
        for (const auto &child : field.Children())
            if (child->GetComponent<TextFieldComponent>() != nullptr)
                return child->Id();
        return std::nullopt;
    }
} // namespace

UiListDialog::UiListDialog(Visual2DCanvas &canvas, const SkinSetSelection &skin, const UiTheme &theme,
                           std::string prefix, ScreenVisual2DManager *visuals)
    : canvas_(canvas), theme_(theme), fonts_(theme.Fonts()), prefix_(std::move(prefix)),
      starIcon_(LeaseIcon(visuals, skin, L"Icons.star")), removeIcon_(LeaseIcon(visuals, skin, L"Icons.x")),
      modal_(canvas, skin, theme, {prefix_, Width, true, true, Borrowed<ScreenVisual2DManager>(visuals), false})
{
    auto &body = modal_.Body();
    headRule_ = CreateRule(body, prefix_ + ".HeadRule");
    view_ = ui_kit::ScrollView(body, {}, ScrollAxis::Vertical, RowHeight, prefix_ + ".View");
    scrollbar_ = ui_kit::Scrollbar(*theme_, *view_, {}, prefix_ + ".Scrollbar");
    add_ = ui_kit::Button(theme_->SecondaryButton(), body, {}, L"", prefix_ + ".Add");
    Layout();
}

ScrollViewComponent &UiListDialog::View() const
{
    return ui_kit::View(*view_);
}

void UiListDialog::Open(const EditableList &list, const Texts &texts)
{
    ClearRows();
    // The last list's captions: the borrows end before their nodes go.
    std::vector<NodeId> captions;
    for (const auto &caption : captions_)
        captions.push_back(caption->Id());
    captions_.clear();
    for (const NodeId id : captions)
        static_cast<void>(modal_.Body().RemoveChild(id));
    columns_ = list.columns;
    starred_ = list.starred;
    for (const auto &column : columns_)
    {
        auto &caption = CreateText(*fonts_, modal_.Body(), prefix_ + ".Caption", CaptionSize, CaptionWeight, Caption);
        SetText(*fonts_, caption, column.caption);
        captions_.emplace_back(caption);
    }
    for (const auto &row : list.rows)
        AddRow(row);
    if (rows_.empty())
        AddRow({});
    modal_.SetTexts(list.title, L"", texts.cancel, texts.apply);
    SetText(*fonts_, *add_, texts.add);
    modal_.SetStatus({});
    modal_.SetVisible(true);
    Layout();
    static_cast<void>(View().SetOffset(0));
    ShowRowsInView();
}

void UiListDialog::Close() noexcept
{
    modal_.SetVisible(false);
    focusRequest_.reset();
}

void UiListDialog::Refuse(const std::wstring_view reason)
{
    modal_.SetStatus(reason);
    Layout();
}

std::optional<NodeId> UiListDialog::TakeFocusRequest() noexcept
{
    return std::exchange(focusRequest_, std::nullopt);
}

void UiListDialog::AddRow(const EditableListRow &texts)
{
    auto &node = View().Content().CreateChild(prefix_ + ".Row");
    node.SetVisible(false); // Until ShowRowsInView finds it in the view.
    Row row;
    row.node = node;
    if (starred_)
        row.star = ui_kit::IconButton(IconLook(*theme_, Caption), node, {}, starIcon_.Get(), L"", "Star");
    for (std::size_t column = 0; column < columns_.size(); ++column)
    {
        auto &field = CreateField(*theme_, node, "Field", false);
        auto &input = FieldInput(field);
        input.SetSubmitReleasesFocus(true);
        const std::wstring_view given = column < texts.size() ? std::wstring_view{texts[column]} : std::wstring_view{};
        input.SetText(given);
        Cell cell{Borrowed<Visual2DNode>(field), std::nullopt};
        if (input.Text() != given)
            cell.cut = CutText{std::wstring(given), std::wstring(input.Text())};
        row.cells.push_back(std::move(cell));
    }
    row.remove = ui_kit::IconButton(IconLook(*theme_, Caption), node, {}, removeIcon_.Get(), L"", "Remove");
    rows_.push_back(std::move(row));
}

void UiListDialog::ClearRows()
{
    std::vector<NodeId> ids;
    for (const auto &row : rows_)
        ids.push_back(row.node->Id());
    // The borrows end before their nodes go.
    rows_.clear();
    for (const NodeId id : ids)
        static_cast<void>(View().Content().RemoveChild(id));
}

void UiListDialog::RemoveRow(const std::size_t index)
{
    if (rows_.size() == 1)
    {
        for (Cell &cell : rows_.front().cells)
        {
            SetFieldText(*cell.field, {});
            cell.cut.reset();
        }
        return;
    }
    const NodeId id = rows_[index].node->Id();
    rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(index));
    static_cast<void>(View().Content().RemoveChild(id));
    LayoutRows();
}

void UiListDialog::MoveToFirst(const std::size_t index)
{
    const auto chosen = rows_.begin() + static_cast<std::ptrdiff_t>(index);
    std::rotate(rows_.begin(), chosen, std::next(chosen));
    LayoutRows();
    static_cast<void>(View().SetOffset(0));
    ShowRowsInView();
}

std::vector<EditableListRow> UiListDialog::ReadRows() const
{
    std::vector<EditableListRow> result;
    for (const Row &row : rows_)
    {
        EditableListRow texts;
        for (const Cell &cell : row.cells)
        {
            const std::wstring_view shown = FieldInput(*cell.field).Text();
            const bool whole = cell.cut.has_value() && cell.cut->shown == shown;
            texts.push_back(whole ? cell.cut->whole : std::wstring(shown));
        }
        result.push_back(std::move(texts));
    }
    return result;
}

float UiListDialog::ColumnLeft(const std::size_t column) const noexcept
{
    const float start = starred_ ? IconButtonSize + ColumnGap : 0.0F;
    return start + static_cast<float>(column) * (ColumnWidth() + ColumnGap);
}

float UiListDialog::ColumnWidth() const noexcept
{
    // The scrollbar's strip stays free beside the rows, also while they do not scroll.
    const float rows = modal_.BodyWidth() - theme_->Scrollbar(ScrollAxis::Vertical).thickness;
    const float icons = (IconButtonSize + ColumnGap) * (starred_ ? 2.0F : 1.0F);
    const float count = static_cast<float>(std::max<std::size_t>(columns_.size(), 1));
    return (rows - icons - ColumnGap * (count - 1)) / count;
}

void UiListDialog::Layout()
{
    modal_.Layout(BodyHeight);
    const float width = modal_.BodyWidth();
    for (std::size_t column = 0; column < captions_.size(); ++column)
        Place(*captions_[column], {ColumnLeft(column), 0, ColumnWidth(), CaptionHeight}, BodyHeight);
    Place(*headRule_, {0, HeadHeight - 1, width, 1}, BodyHeight);
    Place(*view_, {0, ViewTop, width, ViewHeight}, BodyHeight);
    const float rail = theme_->Scrollbar(ScrollAxis::Vertical).thickness;
    scrollbar_->SetBounds({width - rail, 0, rail, ViewHeight});
    Place(*add_, {0, AddTop, AddWidth, AddHeight}, BodyHeight);
    LayoutRows();
}

void UiListDialog::LayoutRows()
{
    View().SetContentLength(RowHeight * static_cast<float>(rows_.size()));
    // Rows stand from the content's top, below zero past the first screen (ScrollViewComponent::Content).
    float bottom = ViewHeight;
    for (std::size_t index = 0; index < rows_.size(); ++index)
    {
        bottom -= RowHeight;
        rows_[index].node->SetBounds({0, bottom, modal_.BodyWidth(), RowHeight});
        LayoutRow(rows_[index], index == 0);
    }
    shownRevision_.reset();
    ShowRowsInView();
}

void UiListDialog::LayoutRow(Row &row, const bool first) const
{
    constexpr float IconTop = (RowHeight - IconButtonSize) / 2, FieldTop = (RowHeight - FieldHeight) / 2;
    if (row.star)
    {
        Place(*row.star, {0, IconTop, IconButtonSize, IconButtonSize}, RowHeight);
        SetIconTint(*row.star, first ? ui_colors::theme::Sun : ui_colors::theme::RuleStrong);
    }
    for (std::size_t column = 0; column < row.cells.size(); ++column)
    {
        auto &field = *row.cells[column].field;
        PlaceField(field, {ColumnLeft(column), FieldTop, ColumnWidth(), FieldHeight}, RowHeight);
        field.SetVisible(first || !columns_[column].firstRowOnly);
    }
    Place(*row.remove, {ColumnLeft(row.cells.size()), IconTop, IconButtonSize, IconButtonSize}, RowHeight);
}

void UiListDialog::ShowRowsInView()
{
    const ScrollViewComponent &view = View();
    if (shownRevision_ == view.Revision())
        return;
    shownRevision_ = view.Revision();
    bool appeared = false;
    for (std::size_t index = 0; index < rows_.size(); ++index)
    {
        auto &node = *rows_[index].node;
        const float top = RowHeight * static_cast<float>(index) - view.Offset();
        const bool inView = top + RowHeight > 0 && top < ViewHeight;
        appeared = appeared || (inView && !node.IsVisible());
        node.SetVisible(inView);
    }
    // Controls paint themselves in their Update, which a hidden row does not get: without this a row would show one
    // frame without its texts and pictures.
    if (appeared && IsOpen())
        canvas_->Update(0.0);
}

UiListDialog::Answer UiListDialog::ProcessRowClick(const NodeId source)
{
    for (std::size_t index = 0; index < rows_.size(); ++index)
    {
        const Row &row = rows_[index];
        if (row.remove->Id() == source)
        {
            RemoveRow(index);
            return {true, std::nullopt};
        }
        if (row.star && row.star->Id() == source)
        {
            MoveToFirst(index);
            return {true, std::nullopt};
        }
    }
    return {true, std::nullopt};
}

std::optional<UiListDialog::Answer> UiListDialog::ProcessField(const Action &action)
{
    for (const Row &row : rows_)
        for (const Cell &cell : row.cells)
        {
            const auto request = FieldRequestOf(std::span{&cell.field, 1}, action);
            if (!request)
                continue;
            StyleField(*cell.field, true);
            if (*request != FieldRequest::Close)
                return Answer{};
            Close();
            return Answer{true, std::nullopt};
        }
    return std::nullopt;
}

UiListDialog::Answer UiListDialog::ProcessAction(const Action &action)
{
    if (!IsOpen())
        return {};
    if (auto answer = ProcessField(action))
        return std::move(*answer);
    if (action.Type() != ActionType::Clicked || !modal_.Owns(action.source))
        return {};
    if (modal_.IsPrimary(action.source))
        return {true, ReadRows()};
    if (modal_.IsCancel(action.source) || modal_.IsClose(action.source))
    {
        Close();
        return {true, std::nullopt};
    }
    if (action.source != add_->Id())
        return ProcessRowClick(action.source);
    AddRow({});
    LayoutRows();
    static_cast<void>(View().SetOffset(View().MaximumOffset()));
    ShowRowsInView();
    // The first field the new row shows.
    const auto &cells = rows_.back().cells;
    const auto shown = std::ranges::find_if(cells, [](const Cell &cell) { return cell.field->IsVisible(); });
    focusRequest_ = shown != cells.end() ? InputOf(*shown->field) : std::nullopt;
    return {true, std::nullopt};
}

UiListDialog::Answer UiListDialog::ProcessInput(const InputState &input, const KeyboardResult &keys)
{
    if (!IsOpen())
        return {};
    ShowRowsInView();
    const auto click = modal_.KeyClick(input, keys);
    return click ? ProcessAction(*click) : Answer{};
}

#pragma once
#include "PhantomCore.h"
#include "Presentation/EditableList.h"
#include "Presentation/UiModal.h"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A window that edits a list: the flat modal with one row of text fields per entry. Each row has a ✕, and a star where
// the list has them; Add puts an empty row at the end. The rows scroll in a fixed height, so the window keeps its size.
// The only row left is emptied, not removed. Apply hands the rows to the opener, which checks them and either Closes
// the window or Refuses them (why shows on the status line and the window stays). Cancel, the close button and Escape
// drop the edit. Enter first ends the typing in a field; pressed again it applies.
class UiListDialog final
{
  public:
    struct Texts
    {
        std::wstring_view add, cancel, apply;
    };
    // What an action or a key of the window meant: handled when it answered one of its controls; the rows Apply handed
    // on, in their order, which the opener takes (Close) or refuses (Refuse).
    struct Answer
    {
        bool handled{};
        std::optional<std::vector<EditableListRow>> rows;
    };

    // canvas, skin, theme: borrowed like UiModal's. prefix names the nodes (<prefix>.Overlay, .Add, .Row...). visuals
    // may be null (tests); the stars and ✕ then have no picture.
    UiListDialog(PhantomCore::Visual2DCanvas &canvas, const SkinSetSelection &skin, const UiTheme &theme,
                 std::string prefix, PhantomCore::ScreenVisual2DManager *visuals);
    UiListDialog(const UiListDialog &) = delete;
    UiListDialog &operator=(const UiListDialog &) = delete;

    // A list without rows opens with one empty row.
    void Open(const EditableList &list, const Texts &texts);
    void Close() noexcept;
    // The opener refuses the handed-on rows: reason shows on the status line and the window stays open.
    void Refuse(std::wstring_view reason);
    [[nodiscard]] bool IsOpen() const noexcept { return modal_.IsVisible(); }
    [[nodiscard]] std::size_t RowCount() const noexcept { return rows_.size(); }
    // The new row's field to give the keyboard focus, once after Add.
    [[nodiscard]] std::optional<PhantomCore::NodeId> TakeFocusRequest() noexcept;
    [[nodiscard]] Answer ProcessAction(const PhantomCore::Action &action);
    // Enter and Escape that no focused field took, and the rows the scroll position shows now. Once in each Update,
    // after the actions.
    [[nodiscard]] Answer ProcessInput(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys);

  private:
    // A text longer than a field holds shows cut; it is handed on whole unless the cut text was edited.
    struct CutText
    {
        std::wstring whole, shown;
    };
    // The nodes are the scroll content's, which owns them.
    struct Cell
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> field;
        std::optional<CutText> cut;
    };
    struct Row
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> node, star, remove;
        std::vector<Cell> cells;
    };

    void AddRow(const EditableListRow &texts);
    void RemoveRow(std::size_t index);
    void ClearRows();
    void MoveToFirst(std::size_t index);
    [[nodiscard]] std::vector<EditableListRow> ReadRows() const;
    void Layout();
    void LayoutRows();
    void LayoutRow(Row &row, bool first) const;
    // Shows the rows in the view and hides the others: a long list costs what its visible rows cost.
    void ShowRowsInView();
    [[nodiscard]] PhantomCore::ScrollViewComponent &View() const;
    [[nodiscard]] float ColumnLeft(std::size_t column) const noexcept;
    [[nodiscard]] float ColumnWidth() const noexcept;
    // The row control a click came from.
    [[nodiscard]] Answer ProcessRowClick(PhantomCore::NodeId source);
    [[nodiscard]] std::optional<Answer> ProcessField(const PhantomCore::Action &action);

    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::Borrowed<const UiFonts> fonts_; // theme_'s.
    const std::string prefix_;
    // The rows' pictures; declared before modal_, whose nodes draw them.
    PhantomCore::ImageLease starIcon_, removeIcon_;
    UiModal modal_;
    // Nodes of the modal's body, which owns them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> headRule_, view_, scrollbar_, add_;
    std::vector<PhantomCore::Borrowed<PhantomCore::Visual2DNode>> captions_;
    std::vector<EditableListColumn> columns_;
    bool starred_{};
    std::vector<Row> rows_;
    std::optional<PhantomCore::NodeId> focusRequest_;
    // The view's revision the visible rows were chosen for; none after the rows changed.
    std::optional<std::uint64_t> shownRevision_;
};

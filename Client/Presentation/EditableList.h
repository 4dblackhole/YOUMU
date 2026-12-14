#pragma once
#include <string>
#include <vector>

// A list of texts the user edits row by row (UiListDialog): what its opener hands over, without any control.
struct EditableListColumn
{
    std::wstring caption;
    // Only the first row shows and edits this column. A row that leaves the first place keeps its text while the list
    // is edited and shows it again when it comes back.
    bool firstRowOnly{};
};

// One text per column.
using EditableListRow = std::vector<std::wstring>;

struct EditableList
{
    std::wstring title;
    std::vector<EditableListColumn> columns;
    std::vector<EditableListRow> rows;
    // Each row has a star: the first row's is gold, and pressing another's moves that row to the first place.
    bool starred{};
};

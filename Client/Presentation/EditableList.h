#pragma once
#include <string>
#include <vector>

// A list of texts the user edits row by row (UiListDialog): what its opener hands over, without any control.
// A row holds one text per column.
using EditableListRow = std::vector<std::wstring>;

struct EditableList
{
    std::wstring title;
    std::vector<std::wstring> columns; // Their captions.
    std::vector<EditableListRow> rows;
    // Each row has a star: the first row's is gold, and pressing another's moves that row to the first place.
    bool starred{};
};

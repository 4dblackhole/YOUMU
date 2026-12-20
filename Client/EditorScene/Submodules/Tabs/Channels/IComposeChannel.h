#pragma once
#include "../../EditorForm.h"
#include "../../EditorTimeAxis.h"
#include "PhantomCore.h"
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// The graph of the chosen effect row in one redraw: the time axis it shares with the ruler and the lane, and its place.
struct ComposeGraph
{
    EditorTimeAxis axis;
    PhantomCore::Rect area;
    [[nodiscard]] float Left() const noexcept { return area.x; }
    [[nodiscard]] float Right() const noexcept { return area.x + area.width; }
    [[nodiscard]] bool Visible(float x, float margin) const noexcept
    {
        return x >= Left() - margin && x <= Right() + margin;
    }
};

// A change of an effect row as its list, the strip and the graph show it: its index in the workspace's list, where it
// is (and that position's compiled time), its kind (changes of one kind share the number) and the kind's colour.
struct ComposeChange
{
    std::size_t row{};
    MusicalPosition at;
    std::size_t kind{};
    PhantomCore::Color mark;
    RhythmTime time{};
};

// One effect row of Compose (editor_layout::EffectRows): its head under the lane, the graph and the list it shows while
// it is the chosen row, and the Inspector's form for its changes. The Compose tab keeps one per row.
class IComposeChannel
{
  public:
    virtual ~IComposeChannel() = default;
    // Text key of the head's caption and the list's title.
    [[nodiscard]] virtual std::string_view CaptionKey() const noexcept = 0;
    // The value at the right end of the head's line `line` (editor_layout::HeadLines); `cursor` is the cursor's
    // position.
    [[nodiscard]] virtual std::wstring HeadValue(MusicalPosition cursor, std::size_t line) const = 0;
    // The head at row: declared once on the Compose tab's heads form, then shown again with the values at the cursor
    // and whether the row is the chosen one. A press on it chooses the row.
    virtual void DeclareHead(EditorForm &heads, PhantomCore::Rect row) = 0;
    virtual void ShowHead(EditorForm &heads, MusicalPosition cursor) = 0;
    // Draws the row's changes on the time axis.
    virtual void DrawGraph(const ComposeGraph &graph) = 0;
    // Draws the list of the row's changes into list, in time order; ListSize is how many it has.
    virtual void DrawList(PhantomCore::Rect list) = 0;
    [[nodiscard]] virtual std::size_t ListSize() const = 0;
    // Opens the row and selects its change `row` (an index of the workspace's list, with the view's Ctrl and Shift),
    // loads it into the Inspector's draft and scrolls the list to it. seek: a single selection also moves the cursor
    // to the change (a press on the list).
    virtual void SelectChange(const EditorActionContext &context, std::size_t row, bool seek) = 0;
    // Adds a change of the draft's kind (else the row's first) at the cursor's Beat tick with the value there (a zone
    // the other state), then selects it.
    virtual void AddAtCursor(const EditorActionContext &context) = 0;
    // The row's changes in time order (equal times in the list's own order). Made again only after the document
    // changes; the reference lasts until the next call.
    [[nodiscard]] virtual const std::vector<ComposeChange> &Entries() = 0;
    // The Inspector's form for the row's changes, inside body: declared again when its controls change (another kind,
    // an Area turned on) or the form was emptied, otherwise shown again with the draft's values.
    virtual void ShowPanel(EditorForm &form, PhantomCore::Rect body) = 0;
};

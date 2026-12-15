#pragma once
#include "../EditorTabDrawing.h"
#include "../../ComposeAutomationTrack.h"
#include "IComposeChannel.h"
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// A value tag on the time axis: white text on `background`, outlined in gold while its row is selected.
void DrawComposeChip(EditorView &, float x, float middle, std::wstring text, PhantomCore::Color background,
                     bool selected, float h = 18);

// What the effect rows share: the row's head, the drawing their graphs and lists have in common, and the rows of their
// Inspector forms.
class ComposeChannel : public IComposeChannel, protected EditorTabDrawing
{
  public:
    [[nodiscard]] std::string_view CaptionKey() const noexcept final { return captionKey_; }
    // The row's button with its caption and the value at its right end, the chosen row's mark and the rule under it.
    void DeclareHead(EditorForm &heads, PhantomCore::Rect row) override;
    void ShowHead(EditorForm &heads, MusicalPosition cursor) override;

  protected:
    ComposeChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts, editor_layout::Channel channel,
                   std::string_view captionKey) noexcept
        : EditorTabDrawing(view, state, texts), channel_(channel), captionKey_(captionKey)
    {
    }

    void Chip(float x, float middle, std::wstring text, PhantomCore::Color background, bool selected, float h = 18)
    {
        DrawComposeChip(view_, x, middle, std::move(text), background, selected, h);
    }
    // The automation value of `type` (and `target`, or any target when empty) at the cursor.
    [[nodiscard]] double AutomationValueAt(EffectCommandType type, std::string_view target, double fallback) const;
    // Whether list row `row` is selected and the Inspector edits this effect row.
    [[nodiscard]] bool SelectedRow(std::size_t row) const;
    // Effect list rows are the commands, then the hit sound changes.
    [[nodiscard]] std::size_t RowOf(const EffectCommand &command) const;

    // A curve's vertical scale in the graph: linear between two values, or logarithmic over 20 Hz..20 kHz for filter
    // cutoffs.
    struct CurveScale
    {
        float top{}, bottom{};
        float bottomValue{}, topValue{};
        bool logarithmic{};
        [[nodiscard]] float Y(double value) const;
    };
    [[nodiscard]] static CurveScale Scale(const ComposeGraph &graph, float bottomValue, float topValue,
                                          bool logarithmic) noexcept;
    // A curve sampled from left to right as a polyline of short boxes, with a dot on each command.
    void PlotCurve(const ComposeGraph &graph, const ComposeAutomationTrack &track, double fallback,
                   PhantomCore::Color color, const CurveScale &scale);

    // A row of the list: its number in the document's list, its cells and their colour.
    struct ListRow
    {
        std::size_t row{};
        std::wstring position, kind, value;
        PhantomCore::Color color{editor_ui::Ink};
    };
    // The list's title, the rows the wheel scrolled to (read by cells for the shown ones only) and — when there is
    // none. select runs with the row pressed.
    void DrawRows(PhantomCore::Rect list, std::size_t count, const std::function<ListRow(std::size_t index)> &cells,
                  void (*select)(const EditorActionContext &, std::size_t row));

    // The Inspector's rows: a caption at the left and the controls after it, one under the other from the body's top.
    static constexpr float PanelRow = 24, PanelControl = 22, PanelCaption = 64, PanelGap = 4;
    // The rest of the row at y beside its caption.
    [[nodiscard]] static constexpr PhantomCore::Rect PanelCell(const PhantomCore::Rect body, const float y) noexcept
    {
        return {body.x + PanelCaption, y + (PanelRow - PanelControl) * .5F, body.width - PanelCaption, PanelControl};
    }
    void PanelCaptionAt(EditorForm &form, PhantomCore::Rect body, float y, std::wstring text) const;
    // One of options, the full width of row.
    [[nodiscard]] EditorForm::Id PanelChoice(EditorForm &form, PhantomCore::Rect row, std::vector<std::wstring> options,
                                             EditorForm::Choose choose) const;
    [[nodiscard]] EditorForm::Id PanelButton(EditorForm &form, PhantomCore::Rect rect, std::wstring text,
                                             EditorAction action, bool primary = false) const;
    // A position: the measure, the beat (none for a change that starts its measure) and the clock button, which types
    // the Beat tick nearest the cursor. write(workspace, measure, fraction) types a position into the draft.
    struct PositionFields
    {
        EditorForm::Id measure, beat;
    };
    [[nodiscard]] PositionFields PanelPosition(EditorForm &form, PhantomCore::Rect cell, EditorFieldCommit measure,
                                               std::optional<EditorFieldCommit> beat,
                                               void (*write)(EditorWorkspace &, const std::string &measure,
                                                             const std::string &fraction)) const;
    // The panel's last row: Delete at the left, Add and Apply at the right.
    struct PanelActions
    {
        EditorForm::Id remove, add, apply;
    };
    [[nodiscard]] PanelActions DeclareActions(EditorForm &form, PhantomCore::Rect body, EditorAction add,
                                              EditorAction apply) const;
    // Delete names how many rows it deletes; off while none is selected.
    void ShowActions(EditorForm &form, const PanelActions &actions, std::size_t selected) const;

    const editor_layout::Channel channel_;

  private:
    struct Head
    {
        EditorForm::Id row, mark, caption, value, rule;
    };
    Head head_{};
    std::optional<bool> shownChosen_;
    // A view of the string literal each channel passes.
    const std::string_view captionKey_;
};

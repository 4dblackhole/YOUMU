#pragma once
#include "../EditorTabDrawing.h"
#include "../../ComposeAutomationTrack.h"
#include "IComposeChannel.h"
#include <array>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// A value tag on the time axis: white text on `background`, outlined in gold while its row is selected.
PhantomCore::Rect DrawComposeChip(EditorView &, float x, float middle, std::wstring text,
                                  PhantomCore::Color background, bool selected, float h = 18);

// What the effect rows share: the row's head, the drawing their graphs and lists have in common, and the rows of their
// Inspector forms.
class ComposeChannel : public IComposeChannel, protected EditorTabDrawing
{
  public:
    [[nodiscard]] std::string_view CaptionKey() const noexcept final { return captionKey_; }
    // A button per line of the row (editor_layout::HeadLines) with the value at its right end, the caption on the first
    // line and the chosen row's mark. The rules between the rows are the Compose tab's (EditorComposeTab::DrawRowRules).
    void DeclareHead(EditorForm &heads, PhantomCore::Rect row) override;
    void ShowHead(EditorForm &heads, MusicalPosition cursor) override;

  protected:
    ComposeChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts, editor_layout::Channel channel,
                   std::string_view captionKey) noexcept
        : EditorTabDrawing(view, state, texts), channel_(channel), captionKey_(captionKey)
    {
    }

    // A chip of change row (none for one that only labels): a press on it selects the change.
    void Chip(float x, float middle, std::wstring text, PhantomCore::Color background, bool selected, float h = 18,
              std::optional<std::size_t> row = std::nullopt)
    {
        const PhantomCore::Rect chip = DrawComposeChip(*view_, x, middle, std::move(text), background, selected, h);
        if (row)
            Control(chip, [this, at = *row](const EditorActionContext &context) { SelectChange(context, at, false); });
    }
    // The automation value of `type` (and `target`, or any target when empty) at the cursor.
    [[nodiscard]] double AutomationValueAt(EffectCommandType type, std::string_view target, double fallback) const;
    // The same at time at.
    [[nodiscard]] double AutomationValueAt(EffectCommandType type, std::string_view target, double fallback,
                                           RhythmTime at) const;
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

    using ListEntry = ComposeChange;
    // The texts of a shown row and their colour.
    struct ListCells
    {
        std::wstring position, kind, value;
        PhantomCore::Color color{editor_ui::Ink};
    };
    // The list: the title with + (AddAtCursor) and Delete, then the rows the wheel scrolled to (cells reads the shown
    // ones only), or — when there is none. A press on a row selects it (SelectChange, which seeks).
    void DrawRows(PhantomCore::Rect list, std::span<const ListEntry> entries,
                  const std::function<ListCells(const ListEntry &)> &cells);
    // The change's own values into the Inspector's draft (a selection, Revert).
    virtual void LoadRow(EditorWorkspace &state, std::size_t row) const = 0;
    // A press on head line `line`: chooses the row.
    virtual void PressHeadLine(const EditorActionContext &context, std::size_t line);
    // How wide the caption is on the head's first line.
    [[nodiscard]] virtual float HeadCaptionWidth() const noexcept;
    [[nodiscard]] std::size_t HeadLineCount() const noexcept { return editor_layout::HeadLines(channel_); }
    // Head line `line`'s place in row, and where the values start after the caption.
    [[nodiscard]] PhantomCore::Rect HeadLine(PhantomCore::Rect row, std::size_t line) const noexcept;
    [[nodiscard]] float HeadValueLeft(PhantomCore::Rect row) const noexcept;

  public:
    void SelectChange(const EditorActionContext &context, std::size_t row, bool seek) override;
    [[nodiscard]] const std::vector<ComposeChange> &Entries() final;

  protected:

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
    // The panel's last row: Revert (the selected change's own values back in the draft) and Apply (the draft over it).
    struct PanelActions
    {
        EditorForm::Id revert, apply;
    };
    [[nodiscard]] PanelActions DeclareActions(EditorForm &form, PhantomCore::Rect body, EditorAction apply) const;

    // The row's changes for Entries, made from the document: each with its compiled time, sorted by it.
    [[nodiscard]] virtual std::vector<ListEntry> BuildEntries() const = 0;
    // Sorts entries by their compiled time, equal times in the order given.
    static void SortByTime(std::vector<ListEntry> &entries);

    const editor_layout::Channel channel_;

  private:
    // Entries as the document of entriesKey_ gave them; every redraw reads them, a document change makes them again.
    std::vector<ComposeChange> entries_;
    std::optional<EditorDocumentKey> entriesKey_;
    struct Head
    {
        // Per line: its button and its value.
        std::array<EditorForm::Id, editor_layout::MaximumHeadLines> lines, values;
        EditorForm::Id mark, caption;
    };
    Head head_{};
    std::optional<bool> shownChosen_;
    // A view of the string literal each channel passes.
    const std::string_view captionKey_; // style-allow(reference-member): static table
};

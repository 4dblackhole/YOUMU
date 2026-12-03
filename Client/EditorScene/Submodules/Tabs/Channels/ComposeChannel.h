#pragma once
#include "../EditorTabDrawing.h"
#include "ComposeAutomationTrack.h"
#include "IComposeChannel.h"
#include <functional>
#include <span>
#include <utility>

// A value tag on the time axis: white text on `background`, outlined in gold while its row is selected.
void DrawComposeChip(EditorView &, float x, float middle, std::wstring text, PhantomCore::Color background,
                     bool selected, float h = 18);

// What the Compose channels share: the channel's place in the head column, the default head row, and the
// drawing their rows and panels have in common.
class ComposeChannel : public IComposeChannel, protected EditorTabDrawing
{
  public:
    [[nodiscard]] std::string_view CaptionKey() const noexcept final { return captionKey_; }
    // Icon, caption and head value; the whole row opens or closes the channel's panel.
    void DrawHead(MusicalPosition cursor) override;

  protected:
    ComposeChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts, editor_layout::Channel channel,
                   std::wstring_view icon, std::string_view captionKey) noexcept
        : EditorTabDrawing(view, state, texts), channel_(channel), icon_(icon), captionKey_(captionKey)
    {
    }

    void Chip(float x, float middle, std::wstring text, PhantomCore::Color background, bool selected, float h = 18)
    {
        DrawComposeChip(view_, x, middle, std::move(text), background, selected, h);
    }
    // The automation value of `type` (and `target`, or any target when empty) at the cursor.
    [[nodiscard]] double AutomationValueAt(EffectCommandType type, std::string_view target, double fallback) const;
    // Effect list rows are the commands, then the hit sound changes; a row is marked while a panel is open.
    [[nodiscard]] bool SelectedRow(std::size_t row) const;
    [[nodiscard]] std::size_t RowOf(const EffectCommand &command) const;

    // A curve's vertical scale in this channel's row: linear between two values, or logarithmic over
    // 20 Hz..20 kHz for filter cutoffs.
    struct CurveScale
    {
        float top{}, bottom{};
        float bottomValue{}, topValue{};
        bool logarithmic{};
        [[nodiscard]] float Y(double value) const;
    };
    [[nodiscard]] CurveScale Scale(float bottomValue, float topValue, bool logarithmic) const noexcept;
    // A curve sampled from left to right as a polyline of short boxes, with a dot on each command.
    void PlotCurve(const ComposeLane &lane, const ComposeAutomationTrack &track, double fallback,
                   PhantomCore::Color color, const CurveScale &scale);

    // Panel parts shared by the list panels.
    void DrawListHeader(PhantomCore::Rect body, std::span<const std::pair<std::wstring_view, float>> columns);
    void DrawListRow(PhantomCore::Rect row, std::span<const std::pair<std::wstring, float>> cells, bool selected,
                     bool primary, EditorAction select, PhantomCore::Color color = editor_ui::Ink);
    // The panel's last row: Delete at the left, Add and Apply at the right; returns the row's top.
    float DrawPanelActions(PhantomCore::Rect body, std::size_t selected, EditorAction remove, EditorAction add,
                           EditorAction apply);
    // `choose` runs with the index of the option pressed.
    void Segmented(PhantomCore::Rect row, std::span<const std::wstring> options, std::size_t selected,
                   std::function<void(const EditorActionContext &, std::size_t)> choose);
    // A clock button beside position fields: fills them with the Beat tick nearest the cursor.
    // write(workspace, measure, fraction) types the cursor's position into a draft.
    void CursorPositionButton(PhantomCore::Rect r,
                              void (*write)(EditorWorkspace &, const std::string &measure, const std::string &fraction));

    static constexpr float RowHeight = 34, ActionHeight = 32, PositionButtonWidth = 32;
    const editor_layout::Channel channel_;

  private:
    // Views of the string literals each channel passes.
    const std::wstring_view icon_;
    const std::string_view captionKey_;
};

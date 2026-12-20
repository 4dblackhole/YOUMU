#pragma once
#include "EffectChannel.h"
#include <array>
#include <optional>
#include <span>
#include <string_view>

// An effect row made of lines, one per kind, one under the other in the graph and named at its right end (Speed: Scroll
// · Note · Overall; Zones: Syncopation · Highlight · Bar lines). The head has a line per kind too, named after the
// row's caption. One line is the target, marked with a gold bar: + and a press on a line's empty place add a change of
// its kind (the graph's at the Beat tick nearest the press); a press on another line first makes that line the target
// and adds nothing. A press on a head line chooses the row and makes that line the target. Choosing a change makes its
// line the target. A line without a kind (Overall speed, which has no effect yet) is pale and never the target. The
// target lasts while the editor is open; it is not saved.
class BundleChannel : public EffectChannel
{
  public:
    // A line: the kind it shows (none for a place kept for a kind to come) and the text key of its name.
    struct Line
    {
        std::optional<EffectCommandType> type;
        std::string_view nameKey;
    };

    // The lines' names after the caption.
    void DeclareHead(EditorForm &heads, PhantomCore::Rect row) override;
    void ShowHead(EditorForm &heads, MusicalPosition cursor) override;
    void DrawGraph(const ComposeGraph &graph) final;
    void SelectChange(const EditorActionContext &context, std::size_t row, bool seek) override;
    // The target line's kind.
    [[nodiscard]] EffectCommandType Target() const noexcept { return target_; }

  protected:
    // lines: a constant table of the row's, one per head line (the first line is the first target).
    BundleChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts, editor_layout::Channel channel,
                  std::string_view captionKey, std::span<const Line> lines) noexcept;
    // Draws line index's changes in its place (band's area; band's axis is the graph's).
    virtual void DrawLine(const ComposeGraph &band, std::size_t index) = 0;
    [[nodiscard]] EditorEffectSelection AddKind() const final { return target_; }
    void PressHeadLine(const EditorActionContext &context, std::size_t line) override;
    [[nodiscard]] float HeadCaptionWidth() const noexcept override;
    [[nodiscard]] std::span<const Line> Lines() const noexcept { return lines_; }

  private:
    void PressLine(const EditorActionContext &context, const ComposeGraph &graph, std::size_t index);

    // Makes line index the target; nothing for a line without a kind.
    void MakeTarget(const EditorActionContext &context, std::size_t index);

    std::span<const Line> lines_;
    EffectCommandType target_;
    std::array<EditorForm::Id, editor_layout::MaximumHeadLines> names_{};
};

#pragma once
#include "ComposeChannel.h"
#include <cstdint>
#include <optional>

// Timing: BPM and measure length at the cursor, the timing directives as chips, and the directive list with
// its form.
class TimingChannel final : public ComposeChannel
{
  public:
    TimingChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : ComposeChannel(view, state, texts, editor_layout::Channel::Timing, "Editor.channelTiming")
    {
    }
    [[nodiscard]] std::wstring HeadValue(MusicalPosition cursor, std::size_t line) const override;
    void DrawGraph(const ComposeGraph &graph) override;
    void DrawList(PhantomCore::Rect list) override;
    [[nodiscard]] std::size_t ListSize() const override;
    void ShowPanel(EditorForm &form, PhantomCore::Rect body) override;
    void AddAtCursor(const EditorActionContext &context) override;

  private:
    // Which controls the form has: a change of any declares it again.
    struct PanelShape
    {
        std::uint64_t texts{};
        EditorTimingKind kind{};
        // The typed delay cuts a section, which the form warns of.
        bool cut{};
        [[nodiscard]] friend bool operator==(const PanelShape &, const PanelShape &) = default;
    };
    struct Panel
    {
        PanelShape shape;
        EditorForm::Id kinds, value, warning;
        PositionFields position;
        PanelActions actions;
    };
    [[nodiscard]] Panel Declare(EditorForm &form, PhantomCore::Rect body, const PanelShape &shape) const;
    [[nodiscard]] std::vector<ListEntry> BuildEntries() const override;
    void LoadRow(EditorWorkspace &state, std::size_t row) const override;
    // Selects the directive the draft just wrote (Add, Apply) and loads it.
    void SelectWritten(EditorWorkspace &state) const;

    std::optional<Panel> panel_;
};

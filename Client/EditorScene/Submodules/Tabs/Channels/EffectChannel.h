#pragma once
#include "ComposeChannel.h"
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// An effect row whose list holds YME rows (automation commands or hit sound changes) and whose Inspector form edits
// them. Both are the same for every such row; the hooks below give each its kinds, its list and its bus row.
class EffectChannel : public ComposeChannel
{
  public:
    void DrawList(PhantomCore::Rect list) final;
    [[nodiscard]] std::size_t ListSize() const final { return ListedRows().size(); }
    void ShowPanel(EditorForm &form, PhantomCore::Rect body) final;
    void AddAtCursor(const EditorActionContext &context) final;

  protected:
    using ComposeChannel::ComposeChannel;

    // The kinds the form edits here, in the order of the type buttons.
    [[nodiscard]] virtual std::vector<EditorEffectSelection> Kinds() const;
    // Whether the form's selection is one of this row's kinds.
    [[nodiscard]] virtual bool Holds(const EditorEffectSelection &selection) const;
    // The kind + and the graph add: the draft's when it is one of this row's, else the row's first.
    [[nodiscard]] virtual EditorEffectSelection AddKind() const;
    // The value a change added at position starts from: what plays there now (a zone turns to its other state). bus: the
    // kind's audio bus, empty without one.
    [[nodiscard]] virtual std::string StartValue(const EditorEffectSelection &kind, const std::string &bus,
                                                 MusicalPosition position) const;
    // Adds a change of AddKind at position with its StartValue, then selects it.
    void AddAt(const EditorActionContext &context, MusicalPosition position);
    // Whether an effect list row (commands, then hit sound changes) belongs here.
    [[nodiscard]] virtual bool Lists(std::size_t row) const;
    // A command's kind in the list.
    [[nodiscard]] virtual std::wstring KindCell(const EffectCommand &command) const;
    // Declares the row at cell.y that picks the audio bus and returns the control that shows it (ShowBus); none by
    // default.
    [[nodiscard]] virtual std::optional<EditorForm::Id> DeclareBus(EditorForm &form, PhantomCore::Rect body,
                                                                   float y) const
    {
        static_cast<void>(form);
        static_cast<void>(body);
        static_cast<void>(y);
        return std::nullopt;
    }
    virtual void ShowBus(EditorForm &form, EditorForm::Id bus) const
    {
        static_cast<void>(form);
        static_cast<void>(bus);
    }

    // choices: the mode's sound choices, which name a hit sound target.
    [[nodiscard]] std::wstring EffectLabel(const EditorEffectSelection &,
                                           std::span<const EditorSoundChoice> choices) const;

  private:
    // Which controls the form has: a change of any declares it again.
    struct PanelShape
    {
        std::uint64_t texts{};
        std::size_t kinds{};
        // How the value is edited; none for a mode without sound choices, whose rows can only be deleted.
        bool editable{}, sound{}, toggle{}, exclude{};
        // The kind may run over an Area, and the draft does.
        bool areaSwitch{}, area{};
        [[nodiscard]] friend bool operator==(const PanelShape &, const PanelShape &) = default;
    };
    struct Panel
    {
        PanelShape shape;
        std::optional<EditorForm::Id> kinds, bus, toggle, value, area, excluded, endValue, curve;
        PositionFields start;
        std::optional<PositionFields> end;
        std::vector<EditorForm::Id> presets;
        PanelActions actions;
    };
    [[nodiscard]] std::vector<std::size_t> ListedRows() const;
    [[nodiscard]] std::vector<ListEntry> BuildEntries() const final;
    [[nodiscard]] ListCells ReadRow(std::size_t row, std::span<const EditorSoundChoice> choices) const;
    void LoadRow(EditorWorkspace &state, std::size_t row) const final;
    // Selects the change the draft just wrote (Add, Apply) and loads it, as the list shows it.
    void SelectWritten(EditorWorkspace &state) const;
    [[nodiscard]] PanelShape ShapeOf(const std::vector<EditorEffectSelection> &kinds) const;
    [[nodiscard]] Panel Declare(EditorForm &form, PhantomCore::Rect body, const PanelShape &shape,
                                const std::vector<EditorEffectSelection> &kinds) const;
    // The controls of one row or a few of the panel at y; each returns where the next row starts.
    [[nodiscard]] float DeclareValue(EditorForm &form, PhantomCore::Rect body, float y, Panel &panel) const;
    [[nodiscard]] float DeclareExclude(EditorForm &form, PhantomCore::Rect body, float y, Panel &panel) const;
    void DeclareArea(EditorForm &form, PhantomCore::Rect body, float y, Panel &panel) const;
    void ShowValues(EditorForm &form, const Panel &panel, const std::vector<EditorEffectSelection> &kinds) const;
    void ShowExclude(EditorForm &form, const Panel &panel) const;
    // Run from the panel's controls with the view's context (EditorActionContext).
    static void SelectEffectType(EditorWorkspace &, const EditorEffectSelection &);

    std::optional<Panel> panel_;
};

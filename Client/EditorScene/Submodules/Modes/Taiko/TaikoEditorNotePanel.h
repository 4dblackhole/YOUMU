#pragma once
#include "../IEditorModeForm.h"
#include "TaikoEditorNoteInspector.h"
#include "TaikoEditorTool.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

// The Inspector while it edits the notes, on the form the Compose tab lends it: one selected note's values to change,
// several notes' counts by kind, or with none selected the chart's. A field's text goes into the draft when Enter or
// leaving it ends the typing; Apply (or that Enter) writes the draft to the note, Revert puts its values back.
class TaikoEditorNotePanel final
{
  public:
    // Declares the rows again when what they show changed (another kind of note, none or several) and shows the values.
    void Show(IEditorModeForm &form, IEditorContext &state, const TextCatalog &catalog);
    // Where the mode draws the picture of each kind the note can become: over the form's blank choice.
    struct KindPlace
    {
        PhantomCore::Rect place;
        int tool{};
    };
    [[nodiscard]] const std::vector<KindPlace> &Kinds() const noexcept { return kinds_; }

  private:
    using Id = IEditorModeForm::Id;
    using Draft = TaikoEditorNoteInspector::Draft;
    // Which of the notes' kinds (Tools) there are, and the panel's contents.
    using KindCounts = std::array<std::size_t, Tools.size()>;
    enum class What : std::uint8_t
    {
        Chart, // Nothing selected.
        Note,
        Notes,
    };
    // What the rows were declared for: a change of any of these declares them again.
    struct Shape
    {
        What what{};
        std::array<float, 4> body{};
        std::uint64_t texts{};
        // The note's tool group, none for an ID no tool makes, and whether its kind has a hit count or ticks (a group
        // holds both: Roll and Tick Roll).
        std::optional<Group> group;
        bool hits{}, ticks{};
        // The counts' rows: a kind there is none of is pale.
        std::array<bool, Tools.size()> present{};
        [[nodiscard]] bool operator==(const Shape &) const = default;
    };
    struct NoteIds
    {
        Id name, kind, startMeasure, startBeat, startTime, endMeasure, endBeat, endTime;
        Id hits, autoHits, tick, ticks, hitSound, speed, volume, revert, apply;
    };
    struct CountIds
    {
        Id total, length, bpm;
        std::array<Id, Tools.size()> kinds;
    };
    // The form, the context and the texts the rows were declared with, for what a callback shows again.
    struct Lent
    {
        PhantomCore::Borrowed<IEditorModeForm> form;
        PhantomCore::Borrowed<IEditorContext> state;
        PhantomCore::Borrowed<const TextCatalog> catalog;
    };
    // Where a row's controls go: its caption's column, then the rest.
    struct Row
    {
        PhantomCore::Rect caption, cell;
    };
    [[nodiscard]] static Row RowAt(PhantomCore::Rect body, float y) noexcept;

    void DeclareNote(const Lent &lent, PhantomCore::Rect body, std::optional<Group> group);
    void DeclareKinds(const Lent &lent, PhantomCore::Rect body, Group group);
    // A position's two fields and its time after them.
    void DeclarePosition(const Lent &lent, const Row &row, std::string Draft::*measure, std::string Draft::*beat,
                         Id &measureId, Id &beatId, Id &timeId);
    void DeclareHits(const Lent &lent, const Row &row);
    void DeclareActions(const Lent &lent, PhantomCore::Rect body);
    void DeclareCounts(const Lent &lent, PhantomCore::Rect body, const Shape &shape);
    [[nodiscard]] Id Caption(const Lent &lent, const Row &row, std::wstring_view text) const;
    [[nodiscard]] Id Value(const Lent &lent, PhantomCore::Rect rect, PhantomCore::TextAlignment alignment) const;
    [[nodiscard]] Id DraftField(const Lent &lent, PhantomCore::Rect rect, std::string Draft::*value);

    // The draft's values in their fields, then what follows from them.
    void ShowNote(const Lent &lent);
    // The times, the automatic hits, the ticks and the buttons for the texts as they stand, typed or committed.
    void ShowTyped(const Lent &lent);
    void ShowCounts(const Lent &lent, const KindCounts &counts);
    // The draft with the texts as they stand in the fields.
    [[nodiscard]] Draft TypedDraft(const IEditorModeForm &form);
    // The hit count `by` from value, from the automatic one when it names none.
    [[nodiscard]] std::string StepHits(const Lent &lent, const std::string &value, int by);
    void Apply(const Lent &lent);

    TaikoEditorNoteInspector inspector_;
    // The note the draft is of, by its head's ID.
    std::optional<std::size_t> edited_;
    std::optional<Shape> shape_;
    NoteIds note_{};
    CountIds counts_{};
    std::vector<KindPlace> kinds_;
};

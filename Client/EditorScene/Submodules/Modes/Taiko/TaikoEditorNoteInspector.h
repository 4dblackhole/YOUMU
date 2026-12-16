#pragma once
#include "../IEditorMode.h"
#include <cstdint>
#include <optional>
#include <string>

// The one note the Inspector edits: its stable ID and an unapplied property draft. The document owns the note; no
// rule/gameplay object is retained by the UI.
class TaikoEditorNoteInspector final
{
  public:
    // Starts a draft of the note with this ID (a tail's is its head's); its partner comes with it.
    void Select(const IEditorDocument &, std::size_t);
    void Clear() noexcept;
    // The note as the document has it now; null while none is selected or it is gone. A draft nothing was changed in
    // follows the document.
    [[nodiscard]] const EditorNoteSelection *Read(const IEditorDocument &);
    // Writes the draft to the selected note; returns why the draft or the document refused it, or nothing.
    [[nodiscard]] std::optional<EditorMessage> Apply(IEditorContext &);
    // Puts the note's own values back in the draft.
    void Revert() { draft_ = original_; }
    struct Draft
    {
        int tool{};
        // UI measures are one-based; beat fractions use the YMP whole-note unit.
        std::string startMeasure, startBeat, endMeasure, endBeat;
        // An empty hit count leaves it to the length (AutoHitCount).
        std::string hitCount, tickDivision, hitSound;
        [[nodiscard]] bool operator==(const Draft &) const = default;
    };
    [[nodiscard]] Draft &Form() noexcept { return draft_; }
    [[nodiscard]] const Draft &Original() const noexcept { return original_; }

  private:
    std::optional<EditorNoteSelection> selected_;
    // The document revision the note was last read at; none makes the next Read read it again.
    std::optional<std::uint64_t> revision_;
    Draft draft_, original_;
};

inline constexpr int MaximumNoteCount = 1024;
// The hits a counted note asks for when its file names none: twelve to a whole note, at least one.
// Nothing where the span's steps cannot be counted exactly (GAME-06 drops such a long note).
[[nodiscard]] std::optional<std::size_t> AutoHitCount(const MusicalTimeline &timeline, MusicalPosition begin,
                                                    MusicalPosition end);

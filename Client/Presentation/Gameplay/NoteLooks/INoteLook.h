#pragma once

#include "NoteParts.h"

// What a look needs to create one note's parts; borrowed for that call only.
struct NoteLookContext
{
    const NoteArt &art; // style-allow(reference-member): one call
    // The Canvas root: focus art and badges sit above the lane.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> hudRoot;
    PhantomCore::Borrowed<const UiFonts> fonts;
    PhantomCore::Color ambientColor;
    NoteId id{};
    bool hasEndTime{};  // The chart gives the note an end time.
    bool hasProgress{}; // The note counts its hits.
};

class IFocusNoteLook;

// How one kind of note is drawn: its head art and the parts it creates. NoteLookFor picks the look of a
// NoteVisualKind; the looks hold no state and live for the whole program.
class INoteLook
{
  public:
    // The head art; its width is the note's diameter.
    [[nodiscard]] virtual const NoteSprite &Head(const NoteArt &art) const noexcept = 0;
    // Creates the parts in drawing order: under layers.root, sized to the head, and HUD-level ones on
    // context.hudRoot.
    virtual void CreateParts(NoteVisualLayers &layers, const NoteLookContext &context) const = 0;
    // Shows this look's head in the nodes a look with the same parts created, without making any. Only the notes
    // whose look changes during play (NotePresentationInfo::VisualNow) need it; the others keep the head they have.
    virtual void ShowHead(NoteVisualLayers &, const NoteArt &, PhantomCore::Color) const {}
    // A balloon or DengDeng's focus behaviour; none for a note that passes the judgement point.
    [[nodiscard]] virtual const IFocusNoteLook *Focus() const noexcept { return nullptr; }

  protected:
    constexpr INoteLook() noexcept = default;
    constexpr INoteLook(const INoteLook &) noexcept = default;
    constexpr INoteLook &operator=(const INoteLook &) noexcept = default;
    ~INoteLook() = default;
};

// A focus note (balloon, DengDeng) stays on the judgement point while it is hit and shows its processing art at the
// screen centre; this is how that art moves.
class IFocusNoteLook
{
  public:
    // The art's scale while it is hit; completion is the accepted share of the required hits (0 to 1).
    [[nodiscard]] virtual float HitScale(float completion) const noexcept = 0;
    // The art's scale while it fades after the note completed; progress runs from 0 to 1 over FocusSuccessDuration.
    [[nodiscard]] virtual float FinishScale(float progress) const noexcept = 0;
    // How many whole turns the art has made at time.
    [[nodiscard]] virtual float Turns(RhythmTime time) const noexcept = 0;

  protected:
    constexpr IFocusNoteLook() noexcept = default;
    constexpr IFocusNoteLook(const IFocusNoteLook &) noexcept = default;
    constexpr IFocusNoteLook &operator=(const IFocusNoteLook &) noexcept = default;
    ~IFocusNoteLook() = default;
};

#pragma once
#include "OptionsCategory.h"

#include <optional>
#include <string>

// A number box of the drawer (the engine NumberBoxComponent) with the drawer's keyboard rules, shared by the global
// offset (Audio) and the resolution's width and height (Display):
// - A value the box commits is applied at once when the box is not being typed in (Enter, a press elsewhere, a
//   released drag). A step made while it keeps the keyboard (the wheel, Up/Down, held for repeats) waits and is
//   applied once when the box gives the keyboard up, another edit starts or the drawer closes, so a held key does not
//   write the options file (or resize the window) every repeat.
// - Taking the keyboard ends the other categories' keyboard edits.
// - Refresh shows the given value unless the box is typed in or dragged: a waiting step and a drag stay shown.
// The box holds no callback into its owner: the owning category passes the value to show and applies what the box
// hands back (ProcessAction, TakePending), so the box never reaches the object that owns it.
class OptionsNumberBox final
{
  public:
    // A handled action of this box: the value the owner applies now, if the action committed one.
    struct Handled
    {
        std::optional<double> apply;
    };

    void Create(OptionsContext &context, PhantomCore::Rect bounds, PhantomCore::NumberBoxRange range,
                PhantomCore::NumberBoxStyle style, const std::string &name, double shown);
    void SetRange(PhantomCore::NumberBoxRange range);
    void Refresh(double shown);
    // This box's action, or nothing for another control's. owner is the category the box belongs to.
    [[nodiscard]] std::optional<Handled> ProcessAction(OptionsContext &context, const OptionsCategory &owner,
                                                       const PhantomCore::Action &action);
    // The step that waited while the box kept the keyboard, now the owner's to apply, store or drop.
    [[nodiscard]] std::optional<double> TakePending() noexcept;
    // Ends the typing (the owner applied TakePending's step first): the box shows shown and gives the keyboard up.
    void EndEdit(double shown);
    [[nodiscard]] bool OwnsKeyboard() const noexcept;
    [[nodiscard]] bool IsDragging() const noexcept;
    [[nodiscard]] PhantomCore::Visual2DNode &Node() const;
    // Forgets the node before the Canvas goes (the owner took the waiting step first).
    void Shutdown() noexcept;

  private:
    [[nodiscard]] PhantomCore::NumberBoxComponent *Find() const noexcept;

    // A node of the options panel's Canvas, which owns it; Shutdown forgets it before the Canvas goes.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> node_;
    std::optional<double> pending_;
    // EndEdit asked the box to give the keyboard up; the engine does it on the keyboard's next turn. Until then the
    // box no longer counts as typing.
    bool releasing_{};
};

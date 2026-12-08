#pragma once
#include "OptionsCategory.h"

#include <functional>
#include <optional>
#include <string>

// A number box of the drawer (the engine NumberBoxComponent) with the drawer's keyboard rules, shared by the global
// offset (Audio) and the resolution's width and height (Display):
// - A value the box commits is applied at once when the box is not being typed in (Enter, a press elsewhere, a
//   released drag). A step made while it keeps the keyboard (the wheel, Up/Down, held for repeats) waits and is
//   applied once when the box gives the keyboard up, another edit starts or the drawer closes, so a held key does not
//   write the options file (or resize the window) every repeat. When the screen goes, a waiting step is stored
//   (Binding::store) without drawing anything, or dropped when the box has no store.
// - Taking the keyboard ends the other categories' keyboard edits.
// - Refresh shows the bound value unless the box is typed in or dragged: a waiting step and a drag stay shown.
class OptionsNumberBox final
{
  public:
    // Where the shown value comes from and where a value goes. They capture the category that owns this box, which
    // outlives it. apply may refresh the drawer; store, used while the screen shuts down, only keeps the value (no
    // drawing, no window calls) and may be empty: then a step still waiting at the end is dropped.
    struct Binding
    {
        std::function<double()> read;
        std::function<void(double)> apply;
        std::function<void(double)> store;
    };

    void Create(OptionsContext &context, PhantomCore::Rect bounds, PhantomCore::NumberBoxRange range,
                PhantomCore::NumberBoxStyle style, const std::string &name, Binding binding);
    void SetRange(PhantomCore::NumberBoxRange range);
    void Refresh();
    // Handles this box's actions; false for another control's. owner is the category the box belongs to.
    bool ProcessAction(OptionsContext &context, const OptionsCategory &owner, const PhantomCore::Action &action);
    // Ends the typing: a waiting step is applied, then the box shows the bound value and gives the keyboard up.
    void EndEdit();
    // Forgets a waiting step, for a value that replaces it.
    void DropPending() noexcept;
    [[nodiscard]] bool OwnsKeyboard() const noexcept;
    [[nodiscard]] bool IsDragging() const noexcept;
    [[nodiscard]] PhantomCore::Visual2DNode &Node() const;
    // The screen is going: a waiting step is stored (or dropped without a store). The node stays known, so a category
    // can finish all its boxes before any forgets its node.
    void Finish() noexcept;
    // Finishes, then forgets the node before the Canvas goes.
    void Shutdown() noexcept;

  private:
    [[nodiscard]] PhantomCore::NumberBoxComponent *Find() const noexcept;
    void ApplyPending();

    Binding binding_;
    // A node of the options panel's Canvas, which owns it; Shutdown forgets it before the Canvas goes.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> node_;
    std::optional<double> pending_;
    // EndEdit asked the box to give the keyboard up; the engine does it on the keyboard's next turn. Until then the
    // box no longer counts as typing.
    bool releasing_{};
};

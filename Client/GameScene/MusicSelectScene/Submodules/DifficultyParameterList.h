#pragma once
#include "DifficultyTable.h"
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include <cstdint>
#include <span>
#include <vector>

// The difficulty panel's list of the numbers the charts are measured by: the parameter file's own names and texts, a
// long fraction cut to a few digits, one row each, a text too long to stand beside its name under it. The Canvas owns the nodes.
class DifficultyParameterList final
{
  public:
    // theme outlives the list; body is the panel's, whose Canvas goes after the list.
    DifficultyParameterList(const UiTheme &theme, PhantomCore::Visual2DNode &body);
    // area: from the body's top left.
    void Layout(PhantomCore::Rect area);
    void SetVisible(bool visible);
    // The numbers do not change while the game runs, so the first call makes the rows.
    void Show(std::span<const DifficultyParameter> parameters);
    // Changes when the rows scroll.
    [[nodiscard]] std::uint64_t ScrollRevision() const;

  private:
    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> body_, area_, view_, scrollbar_;
    bool filled_{};
};

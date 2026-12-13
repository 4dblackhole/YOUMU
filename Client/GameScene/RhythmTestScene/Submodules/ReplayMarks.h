#pragma once
#include "Mode/Results/PlayControlEvent.h"
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include "ReplayControlValues.h"
#include "Texts/TextCatalog.h"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

// Where the original play paused and moved its clock, drawn on the replay's bar: a flag over the bar for Pause, a
// bracket under it for Resume, Rewind (deeper) and Skip, from the departure to the arrival, whose end has an
// arrowhead. Retire ends the play and has no mark. The marks take no pointer: the bar under them still gets the press.
class ReplayMarks final
{
  public:
    // Makes the marks as children of bar (a slider), hidden until Place. bar's Canvas owns them; bar outlives the marks
    // until Clear.
    void Create(PhantomCore::Visual2DNode &bar, std::span<const PlayControlEvent> controls, const UiTheme &theme,
                const TextCatalog &texts);
    // Puts every mark where its times are on a bar over span; times past an end stand at that end.
    void Place(const ReplaySpan &span);
    // Gives hints (of the bar's Canvas) the hint of the mark under pointer, a Canvas point, or takes the last one away.
    // One node the bar's height stands for the pointed mark, so the plate is over the bar and covers no mark, and the
    // number of marks does not weigh on the hints.
    void ShowHint(std::optional<PhantomCore::Point> pointer, PhantomCore::Tooltip &hints);
    // Forgets the nodes; the bar's Canvas removes them.
    void Clear() noexcept;

  private:
    // A bracket's parts, under the mark's node.
    struct Bracket
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> left, right, bottom, arrow;
    };
    struct Mark
    {
        PlayControlEvent event;
        PhantomCore::TooltipContent hint;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> node;
        std::optional<Bracket> bracket; // None for a flag, whose shape never changes.
    };
    static void CreateFlag(PhantomCore::Visual2DNode &node, const UiTheme &theme);
    [[nodiscard]] static Bracket CreateBracket(PhantomCore::Visual2DNode &node, float depth, const UiTheme &theme);
    static void PlaceBracket(const Mark &mark, float from, float to, float railBottom);

    PhantomCore::Borrowed<PhantomCore::Visual2DNode> bar_, hintArea_; // hintArea_: under bar_, drawn as nothing.
    std::vector<Mark> marks_;
    std::optional<std::size_t> hinted_; // The mark whose hint hintArea_ has now.
};

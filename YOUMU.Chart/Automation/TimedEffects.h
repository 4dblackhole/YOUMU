#pragma once
#include "Model/Submodules/CompiledChart.h"
#include <map>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// A chart's effects as one play uses them, with the lookup by time. Commands of one time keep the order given: the
// last one holds.
class TimedEffects final
{
  public:
    TimedEffects() = default;
    // `ignoreSpeed` leaves out the speed effects (NSV).
    TimedEffects(std::vector<CompiledEffectCommand> commands, bool ignoreSpeed);
    // The index points into commands_: moving keeps both, a copy would point into the source.
    TimedEffects(TimedEffects &&) noexcept = default;
    TimedEffects &operator=(TimedEffects &&) noexcept = default;
    TimedEffects(const TimedEffects &) = delete;
    TimedEffects &operator=(const TimedEffects &) = delete;
    ~TimedEffects() = default;

    // The command of `type` in force at `time`; null without one.
    [[nodiscard]] const CompiledEffectCommand *Find(EffectCommandType type, RhythmTime time) const;
    // The NoteSpeed the play scrolls by at `time`. The Error of a curve with no value there is at its own line
    // (load-time validation samples only 129 points, so a curve may still fail at a note or a measure start); one of a
    // value that cannot scroll (not positive and finite) is at `where` and names `what`.
    [[nodiscard]] std::variant<double, Diagnostic> NoteSpeed(RhythmTime time, const SourceLocation &where,
                                                             std::string_view what) const;
    // Ends the lookup.
    [[nodiscard]] std::vector<CompiledEffectCommand> TakeCommands() &&;

  private:
    std::vector<CompiledEffectCommand> commands_;
    std::map<std::pair<EffectCommandType, RhythmTime>, const CompiledEffectCommand *> index_;
};

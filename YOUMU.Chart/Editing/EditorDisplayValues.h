#pragma once

#include "Automation/AutomationFallback.h"
#include "Editing/IEditorDocument.h"

#include <cstdint>
#include <string_view>

// What a display shows of an effect where it is drawn, and what it remembers between draws. Where a curve has no
// value (load-time validation samples only 129 points), the display gives that curve's last good value, else its From
// value, keeps the first such failure in Error until the document next changes (Revision), and never throws for one
// (AutomationFallback). The memory is the view's, not the document's: its keys are the commands of the document it was
// last asked about, and it empties when that document's Revision moves on, so no key outlives its command.
class EditorDisplayValues final
{
  public:
    // The value of the effect of `type` in force at `position`, or `fallback` when there is none.
    [[nodiscard]] double EffectValueAt(const IEditorDocument &document, EffectCommandType type, MusicalPosition position,
                                       double fallback = 1);
    // `command` is one of the document's Effects().commands, sampled at `progress` (0..1) of its Area.
    [[nodiscard]] double CurveValueAt(const IEditorDocument &document, const EffectCommand &command, double progress);
    // "file:line [target] cause" of the first curve that had no value since the document last changed; empty when none had.
    [[nodiscard]] std::string_view Error(const IEditorDocument &document) const noexcept;

  private:
    // Empties the memory when the document is not the revision it was made for.
    void Follow(const IEditorDocument &document);

    AutomationFallback fallback_;
    std::uint64_t revision_{};
};

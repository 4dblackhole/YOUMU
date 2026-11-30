#pragma once
#include "Editing/IEditorDocument.h"
#include <string_view>
#include <utility>
#include <vector>

// One automation lane: commands of one type and target in compiled order, with their compiled spans.
// It borrows the document's commands and lives only within one build, while the document is unchanged.
struct ComposeAutomationTrack
{
    std::vector<const EffectCommand *> commands;
    std::vector<std::pair<RhythmTime, RhythmTime>> spans;
};
// Commands at positions a negative delay cut away do not take effect, as in play.
[[nodiscard]] ComposeAutomationTrack BuildAutomationTrack(const IEditorDocument &, EffectCommandType,
                                                          std::string_view target, bool anyTarget);
[[nodiscard]] double TrackValueAt(const ComposeAutomationTrack &, RhythmTime, double fallback);

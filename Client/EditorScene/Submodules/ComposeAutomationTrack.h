#pragma once
#include "Editing/EditorDisplayValues.h"
#include "Editing/IEditorDocument.h"
#include <string_view>
#include <utility>
#include <vector>

// One automation lane: commands of one type and target in compiled order, with their compiled spans.
// It borrows the document and its commands and lives only within one build, while the document is unchanged.
struct ComposeAutomationTrack
{
    const IEditorDocument &document; // style-allow(reference-member): domain type: no anchor
    std::vector<const EffectCommand *> commands;
    std::vector<std::pair<RhythmTime, RhythmTime>> spans;
};
// Commands at positions a negative delay cut away do not take effect, as in play.
[[nodiscard]] ComposeAutomationTrack BuildAutomationTrack(const IEditorDocument &, EffectCommandType,
                                                          std::string_view target, bool anyTarget);
// The lane's value at `time`. Inside an Area whose curve has no value there it is the display value
// (EditorDisplayValues::CurveValueAt): the curve's last good value, else its From value; it does not throw for one.
[[nodiscard]] double TrackValueAt(const ComposeAutomationTrack &, EditorDisplayValues &, RhythmTime, double fallback);

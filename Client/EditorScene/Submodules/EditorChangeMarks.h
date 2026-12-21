#pragma once
#include "ComposeAutomationTrack.h"
#include "EditorForms.h"
#include "Editing/IEditorDocument.h"
#include "Modes/IEditorMode.h"
#include "Presentation/UiTheme.h"
#include <span>
#include <utility>
#include <vector>

// One change of an effect row (a timing directive, an automation command or a hit sound change): its row, its index in
// that row's list (the timing directives; the effect list's commands, then its hit sound changes), where it is and the
// colour of its kind. The list, the strip under the lane and the timeline all show the same marks.
struct EditorChangeMark
{
    EditorPanel row{};
    std::size_t index{};
    MusicalPosition position;
    PhantomCore::Color color;
};

// Every change of the chart, timing first, each list in its own order. choices: the mode's sound choices (the first is
// Don's colour, the second Kat's).
[[nodiscard]] std::vector<EditorChangeMark> ChangeMarks(const IEditorDocument &document,
                                                        const UiTheme::ComposeLooks &looks,
                                                        std::span<const EditorSoundChoice> choices);
[[nodiscard]] PhantomCore::Color TimingColor(const TimingDirective &directive, const UiTheme::ComposeLooks &looks);
[[nodiscard]] PhantomCore::Color EffectColor(const EffectCommand &command, const UiTheme::ComposeLooks &looks);
[[nodiscard]] PhantomCore::Color HitSoundColor(int keyType, std::span<const EditorSoundChoice> choices,
                                               const UiTheme::ComposeLooks &looks);
// Where Highlight is on, from each On to the next Off (or end), in the chart's time. track: the document's
// Highlight track (IEditorContext::AutomationTrack).
[[nodiscard]] std::vector<std::pair<RhythmTime, RhythmTime>> HighlightSpans(const ComposeAutomationTrack &track,
                                                                          RhythmTime end);

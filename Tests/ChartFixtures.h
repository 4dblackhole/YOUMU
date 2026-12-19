#pragma once
#include "Editing/ChartEditor.h"
#include "Editing/EditorDisplayValues.h"
#include "Timing/MusicalTimeline.h"

#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

// The timeline or editor of a test fixture. A fixture breaks no rule, so a rejection fails the test with its words.
[[nodiscard]] inline MusicalTimeline MakeTimeline(const PatternDocument &pattern, RhythmDuration offset = {})
{
    auto built = MusicalTimeline::TryCreate(pattern, offset);
    if (const auto *rejection = std::get_if<TimelineRejection>(&built))
        // style-allow(throw): a fixture that breaks a rule fails the test.
        throw std::runtime_error("Fixture timeline: " + rejection->error.message);
    return std::get<MusicalTimeline>(std::move(built));
}

// What a display shows of an effect on a document, with no memory of earlier draws (a fresh EditorDisplayValues).
[[nodiscard]] inline double EffectValueOf(const IEditorDocument &document, EffectCommandType type, MusicalPosition position,
                                          double fallback = 1)
{
    EditorDisplayValues display;
    return display.EffectValueAt(document, type, position, fallback);
}

[[nodiscard]] inline ChartEditor MakeEditor(PatternDocument pattern, EffectDocument effects = {},
                                            RhythmDuration offset = {})
{
    auto created = ChartEditor::TryCreate(std::move(pattern), std::move(effects), offset);
    if (const auto *error = std::get_if<EditError>(&created))
        // style-allow(throw): a fixture that breaks a rule fails the test.
        throw std::runtime_error("Fixture editor: " + error->message);
    return std::get<ChartEditor>(std::move(created));
}

// The same editor, owned as an editor workspace takes it.
[[nodiscard]] inline std::unique_ptr<ChartEditor> MakeEditorPtr(PatternDocument pattern, EffectDocument effects = {},
                                                                RhythmDuration offset = {})
{
    return std::make_unique<ChartEditor>(MakeEditor(std::move(pattern), std::move(effects), offset));
}

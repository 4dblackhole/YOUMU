#pragma once
#include "Model/Submodules/EditError.h"
#include "Model/Submodules/EffectDocument.h"
#include <optional>

class MusicalTimeline;
// Shared semantic rules for file parsing, editing and session construction. Each Check returns the first rule a
// document breaks; a broken rule in a file or an edit is expected, so it is a value, never an exception.
[[nodiscard]] std::optional<EditError> CheckEffectValue(EffectCommandType type, double value);
[[nodiscard]] std::optional<EditError> CheckEffectCommand(const EffectCommand &command);
// The smallest value of a command at the points CheckEffectCommand samples: its ends, and an Area's samples.
[[nodiscard]] double SmallestCheckedValue(const EffectCommand &command);
[[nodiscard]] std::optional<EditError> CheckEffectDocument(const EffectDocument &document);
[[nodiscard]] std::optional<EditError> CheckEffectPositions(const EffectDocument &document,
                                                            const MusicalTimeline &timeline);
// Compiles the [Interpolation] entries and points each Area at its curve. A syntax error or an undefined
// curve stops it there, leaving the commands before it resolved.
[[nodiscard]] std::optional<EditError> TryResolveEffectInterpolations(EffectDocument &document);

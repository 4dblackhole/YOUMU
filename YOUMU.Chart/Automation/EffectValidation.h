#pragma once
#include "Model/Submodules/EditError.h"
#include "Model/Submodules/EffectDocument.h"
#include <optional>

class MusicalTimeline;
// Shared semantic rules for file parsing, editing and session construction. Each Check returns the first rule a
// document breaks, in the order the Validate form throws it (std::invalid_argument with the same message).
// The editor uses the Check forms; parsers and session builders keep the throwing ones.
[[nodiscard]] std::optional<EditError> CheckEffectValue(EffectCommandType type, double value);
[[nodiscard]] std::optional<EditError> CheckEffectCommand(const EffectCommand &command);
[[nodiscard]] std::optional<EditError> CheckEffectDocument(const EffectDocument &document);
[[nodiscard]] std::optional<EditError> CheckEffectPositions(const EffectDocument &document,
                                                            const MusicalTimeline &timeline);
// Compiles the [Interpolation] entries and points each Area at its curve. A syntax error or an undefined
// curve stops it there, leaving the commands before it resolved.
[[nodiscard]] std::optional<EditError> TryResolveEffectInterpolations(EffectDocument &document);
void ValidateEffectValue(EffectCommandType type, double value);
void ValidateEffectCommand(const EffectCommand &command);
void ResolveEffectInterpolations(EffectDocument &document);
void ValidateEffectDocument(const EffectDocument &document);
void ValidateEffectPositions(const EffectDocument &document, const MusicalTimeline &timeline);

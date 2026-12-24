#pragma once
#include "Mode/PlayGameMode.h"

[[nodiscard]] std::vector<ModeInputLayout> AvailableInputLayouts();
[[nodiscard]] bool IsSupportedPlayGameMode(std::string_view id) noexcept;
// The mode a chart names, or null when no installed mode has that id (a chart for a mode this build lacks).
[[nodiscard]] std::unique_ptr<IPlayGameMode> TryCreatePlayGameMode(std::string_view id,
                                                                   PlaySessionOptions options = {});
// The play options mode `id` declares (IPlayGameMode::OptionDefinitions); none for a mode this build lacks.
[[nodiscard]] std::vector<ModeOptionDefinition> ModeOptionDefinitions(std::string_view id);
// The judgement that ranks two plays of the same score in mode `id` (IPlayGameMode::TieBreakJudgement); empty for a mode
// this build lacks.
[[nodiscard]] std::string TieBreakJudgement(std::string_view id);
// Whether mode `id` can play a chart itself (IPlayGameMode::CanAutoPlay); no for a mode this build lacks.
[[nodiscard]] bool CanAutoPlay(std::string_view id);
// The chosen options as mode `id` plays them: Auto is off where the mode cannot play itself.
[[nodiscard]] PlayOptions PlayOptionsIn(std::string_view id, PlayOptions options);

// Uses the same mode construction as gameplay; unsupported/invalid charts stay unknown, and so does a count
// whose stop was requested (the caller that cancelled checks its own token).
[[nodiscard]] std::optional<std::size_t> CountPlayableNotes(
    const PatternDocument& pattern, const EffectDocument& effects = {}, std::stop_token stop = {});

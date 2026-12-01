#pragma once
#include "Mode/PlayGameMode.h"

[[nodiscard]] std::vector<ModeInputLayout> AvailableInputLayouts();
[[nodiscard]] bool IsSupportedPlayGameMode(std::string_view id) noexcept;
// The mode a chart names, or null when no installed mode has that id (a chart for a mode this build lacks).
[[nodiscard]] std::unique_ptr<IPlayGameMode> TryCreatePlayGameMode(std::string_view id,
                                                                   PlaySessionOptions options = {});
// The same, throwing std::invalid_argument for an unknown id. Kept for PlaySessionLoader and
// GameplaySessionFactory, which the owned-workers work is changing; they move to TryCreatePlayGameMode after it.
[[nodiscard]] std::unique_ptr<IPlayGameMode> CreatePlayGameMode(std::string_view id,
                                                                PlaySessionOptions options = {});
// The play options mode `id` declares (IPlayGameMode::OptionDefinitions); none for a mode this build lacks.
[[nodiscard]] std::vector<ModeOptionDefinition> ModeOptionDefinitions(std::string_view id);

// Uses the same mode construction as gameplay; unsupported/invalid charts stay unknown, and so does a count
// whose stop was requested (the caller that cancelled checks its own token).
[[nodiscard]] std::optional<std::size_t> CountPlayableNotes(
    const PatternDocument& pattern, const EffectDocument& effects = {}, std::stop_token stop = {});

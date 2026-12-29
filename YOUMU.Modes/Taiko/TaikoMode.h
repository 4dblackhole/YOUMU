#pragma once

#include "Mode/PlayGameMode.h"
#include "Model/Submodules/TimedChart.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include "Taiko/Submodules/TaikoSoundIds.h"

#include <array>
#include <cstddef>
#include <variant>

class TaikoMode final : public IPlayGameMode
{
  public:
    explicit TaikoMode(PlaySessionOptions options = {}) : options_(std::move(options))
    {
    }
    [[nodiscard]] ModeInputLayout InputLayout() const override;
    [[nodiscard]] std::string_view Id() const noexcept override;
    [[nodiscard]] ModeLoadResult LoadSession(
        const std::filesystem::path &patternPath,
        const std::optional<std::filesystem::path> &effectPath = std::nullopt,
        std::stop_token stop = {}) const override;
    [[nodiscard]] ModeLoadResult LoadOsuSession(const std::filesystem::path &path, const IOsuChartReader &reader,
                                                std::stop_token stop = {}) const override;
    [[nodiscard]] ModeLoadResult CreateSession(
        const PatternDocument &pattern,
        const EffectDocument &effects = {},
        std::stop_token stop = {}) const override;
    [[nodiscard]] std::optional<std::vector<PlayedNote>> PlayedNotes(const PatternDocument &pattern) const override;
    [[nodiscard]] PlayResultLoad LoadResult(PlayResultSummary summary, std::string_view detail) const override;
    [[nodiscard]] std::optional<AttemptReplay> CreateAutoPlay(const PlaySession &session) const override;
    [[nodiscard]] bool CanAutoPlay() const noexcept override { return true; }
    // Max strokes (TaikoModeOptions.h).
    [[nodiscard]] std::vector<ModeOptionDefinition> OptionDefinitions() const override;
    // MAX: it scores the same as PERFECT.
    [[nodiscard]] std::string_view TieBreakJudgement() const noexcept override;

  private:
    // What a session is built with besides its chart: the player's options, with Taiko's own at their defaults where the
    // player chose none, and the keys. Or why those do not fit.
    struct SessionSetup
    {
        PlaySessionOptions options;
        ModeInputLayout layout;
    };
    [[nodiscard]] std::variant<SessionSetup, std::string> PrepareSetup() const;

    PlaySessionOptions options_;
};

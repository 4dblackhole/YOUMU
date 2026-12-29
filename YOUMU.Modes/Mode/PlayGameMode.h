#pragma once
#include "Mode/IOsuChartReader.h"
#include "Mode/ModeInputLayout.h"
#include "Mode/ModeOptions.h"
#include "Mode/PlayedNote.h"
#include "Mode/Results/IPlayResult.h"
#include "Mode/Submodules/PlaySession.h"
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

struct ModeLoadResult
{
    std::unique_ptr<PlaySession> session;
    std::vector<Diagnostic> diagnostics;
    // The load stopped early because it was cancelled (Parsing/LoadCancellation.h): no session and no
    // diagnostics, and not a fault of the chart. Whoever cancelled it discards it.
    bool cancelled{};

    [[nodiscard]] bool Succeeded() const noexcept;
    // Why a load that did not succeed failed (UTF-8): its first diagnostic.
    [[nodiscard]] std::string Problem() const;
    // A load that ended with one problem.
    [[nodiscard]] static ModeLoadResult Failed(Diagnostic problem);
    [[nodiscard]] static ModeLoadResult Cancelled()
    {
        ModeLoadResult result;
        result.cancelled = true;
        return result;
    }
};

class IPlayGameMode
{
  public:
    virtual ~IPlayGameMode() = default;
    [[nodiscard]] virtual ModeInputLayout InputLayout() const = 0;
    [[nodiscard]] virtual std::string_view Id() const noexcept = 0;
    [[nodiscard]] virtual ModeLoadResult LoadSession(
        const std::filesystem::path &patternPath,
        const std::optional<std::filesystem::path> &effectPath = std::nullopt,
        std::stop_token stop = {}) const = 0;
    // The same for a .osu file. A mode that plays none refuses it.
    [[nodiscard]] virtual ModeLoadResult LoadOsuSession(const std::filesystem::path &path, const IOsuChartReader &reader,
                                                        std::stop_token stop = {}) const;
    [[nodiscard]] virtual ModeLoadResult CreateSession(
        const PatternDocument &pattern,
        const EffectDocument &effects = {},
        std::stop_token stop = {}) const = 0;
    // The notes a session of `pattern` plays, in time order, at rate 1 and without an offset: the lines play ignores
    // are left out. Nothing for a chart that cannot be played and for a mode that does not list its notes.
    [[nodiscard]] virtual std::optional<std::vector<PlayedNote>> PlayedNotes(const PatternDocument &pattern) const;
    // Rebuilds a recorded result from the summary its record restored and the detail its result saved
    // (IPlayResult::SaveDetail).
    // A damaged detail, and a mode that keeps none, are refused with the reason.
    [[nodiscard]] virtual PlayResultLoad LoadResult(PlayResultSummary summary, std::string_view detail) const;
    // The perfect play of `session`, made by this mode, as a replay to run on it or on another session of the same chart
    // and options (Mode/Replay/AutoPlay.h). It uses the mode's default keys (InputLayout), not the player's. Nothing
    // for a mode that cannot play itself.
    [[nodiscard]] virtual std::optional<AttemptReplay> CreateAutoPlay(const PlaySession &session) const;
    // Whether CreateAutoPlay gives one, asked before there is a session; a mode overrides both or neither.
    [[nodiscard]] virtual bool CanAutoPlay() const noexcept;
    // The integer play options this mode declares for itself (ModeOptionDefinition). The option panels, record
    // filters and records show and store exactly these; a mode without any keeps the empty default.
    [[nodiscard]] virtual std::vector<ModeOptionDefinition> OptionDefinitions() const;
    // The judgement (a key of its results' JudgementCounts) that ranks two plays of the same score: the play with more
    // of them is the higher record (GAME-02.15). Empty, the default, when the mode has none.
    [[nodiscard]] virtual std::string_view TieBreakJudgement() const noexcept;
    // Turns the chosen mode options into the ones a session of this mode plays with: only this mode's keys, a
    // missing one at its default. Says why a value is outside its range instead, leaving `values` as it was.
    [[nodiscard]] std::optional<std::string> PrepareOptions(ModeOptionValues &values) const;
};

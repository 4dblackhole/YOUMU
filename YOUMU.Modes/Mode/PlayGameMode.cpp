#include "Mode/PlayGameMode.h"

bool ModeLoadResult::Succeeded() const noexcept
{
    if (session == nullptr)
    {
        return false;
    }
    return std::ranges::none_of(diagnostics, [](const Diagnostic &diagnostic) {
        return diagnostic.severity == DiagnosticSeverity::Error;
    });
}

std::string ModeLoadResult::Problem() const
{
    return diagnostics.empty() ? std::string("Unknown chart error.") : diagnostics.front().message;
}

ModeLoadResult ModeLoadResult::Failed(Diagnostic problem)
{
    ModeLoadResult result;
    result.diagnostics.push_back(std::move(problem));
    return result;
}

ModeLoadResult IPlayGameMode::LoadOsuSession(const std::filesystem::path &path, const IOsuChartReader &,
                                             std::stop_token) const
{
    return ModeLoadResult::Failed(
        {DiagnosticSeverity::Error, {path, 1, 1}, "This game mode does not play .osu charts."});
}

std::optional<std::vector<PlayedNote>> IPlayGameMode::PlayedNotes(const PatternDocument &) const
{
    return std::nullopt;
}

PlayResultLoad IPlayGameMode::LoadResult(PlayResultSummary, std::string_view) const
{
    return {nullptr, "This game mode keeps no result detail."};
}

std::optional<AttemptReplay> IPlayGameMode::CreateAutoPlay(const PlaySession &) const
{
    return std::nullopt;
}

bool IPlayGameMode::CanAutoPlay() const noexcept
{
    return false;
}

std::vector<ModeOptionDefinition> IPlayGameMode::OptionDefinitions() const
{
    return {};
}

std::string_view IPlayGameMode::TieBreakJudgement() const noexcept
{
    return {};
}

std::optional<std::string> IPlayGameMode::PrepareOptions(ModeOptionValues &values) const
{
    const auto definitions = OptionDefinitions();
    return PrepareModeOptions(values, definitions);
}

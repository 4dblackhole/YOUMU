#include "Taiko/TaikoMode.h"
#include "Automation/EffectValidation.h"
#include "Catalog/ChartHash.h"
#include "Catalog/OsuChartFile.h"
#include "Parsing/ChartParser.h"
#include "Parsing/LoadCancellation.h"
#include "Timing/MusicalTimeline.h"
#include <variant>
#include "Taiko/Submodules/TaikoChartNotes.h"
#include "Taiko/Submodules/TaikoChartReading.h"
#include "Taiko/Submodules/TaikoInputBinding.h"
#include "Taiko/Submodules/TaikoSessionBuilder.h"
#include "Taiko/TaikoAutoPlay.h"
#include "Taiko/TaikoModeOptions.h"
#include "Taiko/Results/TaikoResultArchive.h"

ModeInputLayout TaikoMode::InputLayout() const
{
    static constexpr std::array ids{"LeftKat", "LeftDon", "RightDon", "RightKat"};
    static constexpr std::array names{"Left Kat", "Left Don", "Right Don", "Right Kat"};
    ModeInputLayout layout{"Taiko", {}, true};
    for (std::size_t i = 0; i < TaikoInputBindings.size(); ++i)
    {
        const auto &source = TaikoInputBindings[i];
        ModeInputBinding binding{
            ids[i], names[i], static_cast<NoteAction>(source.action), {source.primaryKey}};
        for (const auto key : source.secondaryKeys)
            if (key)
                binding.keys.push_back(key);
        binding.keys.resize(4, 0);
        layout.bindings.push_back(std::move(binding));
    }
    return layout;
}

std::string_view TaikoMode::Id() const noexcept
{
    return "Taiko";
}

ModeLoadResult TaikoMode::LoadSession(
    const std::filesystem::path &patternPath,
    const std::optional<std::filesystem::path> &effectPath, std::stop_token stop) const
{
    // Cancellation is checked between the stages: each file, then the session (Parsing/LoadCancellation.h).
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    const ChartParser parser;
    // Each file is hashed just before it is parsed, so the version names the bytes this session plays.
    const auto patternHash = TryChartFileHash(patternPath);
    ParseResult<PatternDocument> pattern = parser.ParsePatternFile(patternPath);
    ParseResult<EffectDocument> effect;
    const auto resolvedEffect = effectPath ? *effectPath : pattern.document.effectFile.empty()
        ? std::filesystem::path{} : patternPath.parent_path() / pattern.document.effectFile;
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    std::optional<std::string> effectHash;
    if (!resolvedEffect.empty())
    {
        effectHash = TryChartFileHash(resolvedEffect);
        effect = parser.ParseEffectFile(resolvedEffect);
    }
    // A file that could not be hashed leaves the session without a version, like one made from a document.
    const bool hashed = patternHash && (resolvedEffect.empty() || effectHash);
    auto chartVersion = hashed ? ChartVersionOf(*patternHash, effectHash) : std::nullopt;
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();

    ModeLoadResult result;
    result.diagnostics = std::move(pattern.diagnostics);
    result.diagnostics.insert(result.diagnostics.end(),
                              std::make_move_iterator(effect.diagnostics.begin()),
                              std::make_move_iterator(effect.diagnostics.end()));
    if (std::ranges::any_of(result.diagnostics, [](const Diagnostic &diagnostic) {
            return diagnostic.severity == DiagnosticSeverity::Error;
        }))
    {
        return result;
    }

    ModeLoadResult created = CreateSession(pattern.document, effect.document, stop);
    if (created.cancelled)
        return created;
    result.session = std::move(created.session);
    if (result.session)
        result.session->SetChartVersion(std::move(chartVersion));
    result.diagnostics.insert(result.diagnostics.end(),
                              std::make_move_iterator(created.diagnostics.begin()),
                              std::make_move_iterator(created.diagnostics.end()));
    return result;
}

ModeLoadResult TaikoMode::CreateSession(const PatternDocument &pattern,
                                        const EffectDocument &effects, std::stop_token stop) const
{
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    // A problem that stops the session is reported at the chart's first line.
    const auto failed = [&pattern](std::string message) {
        return ModeLoadResult::Failed({DiagnosticSeverity::Error, {pattern.sourcePath, 1, 1}, std::move(message)});
    };
    auto resolved = effects;
    if (auto error = TryResolveEffectInterpolations(resolved))
        return failed(std::move(error->message));
    if (auto error = CheckEffectDocument(resolved))
        return failed(std::move(error->message));
    // Options that do not fit are reported like a chart problem.
    auto prepared = PrepareSetup();
    if (auto *problem = std::get_if<std::string>(&prepared))
        return failed(std::move(*problem));
    auto &setup = std::get<SessionSetup>(prepared);
    auto chart = ReadTaikoChart(pattern, resolved, setup.options, stop);
    if (auto *refused = std::get_if<ModeLoadResult>(&chart))
        return std::move(*refused);
    return TaikoSessionBuilder::CreateSession(std::get<TimedChart>(std::move(chart)), setup.options,
                                              std::move(setup.layout), stop);
}

ModeLoadResult TaikoMode::LoadOsuSession(const std::filesystem::path &path, const IOsuChartReader &reader,
                                         std::stop_token stop) const
{
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    auto prepared = PrepareSetup();
    if (auto *problem = std::get_if<std::string>(&prepared))
        return ModeLoadResult::Failed({DiagnosticSeverity::Error, {path, 1, 1}, std::move(*problem)});
    auto &setup = std::get<SessionSetup>(prepared);
    auto file = ReadOsuChartFile(path);
    if (auto *unread = std::get_if<Diagnostic>(&file))
        return ModeLoadResult::Failed(std::move(*unread));
    const auto &[text, hash] = std::get<OsuChartText>(file);
    if (ChartLoadStopped(stop))
        return ModeLoadResult::Cancelled();
    auto chart = reader.Read(text, path, setup.options);
    if (auto *refused = std::get_if<Diagnostic>(&chart))
        return ModeLoadResult::Failed(std::move(*refused));
    auto created = TaikoSessionBuilder::CreateSession(std::get<TimedChart>(std::move(chart)), setup.options,
                                                      std::move(setup.layout), stop);
    if (created.session && hash)
        created.session->SetChartVersion(OsuChartVersionOf(*hash));
    return created;
}

std::variant<TaikoMode::SessionSetup, std::string> TaikoMode::PrepareSetup() const
{
    auto layout = ResolveInputLayout(InputLayout(), options_.inputKeys);
    if (auto *problem = std::get_if<std::string>(&layout))
        return std::move(*problem);
    if (auto problem = options_.play.Problem())
        return std::move(*problem);
    // The session plays (and its result and record keep) Taiko's own options, a missing one at its default.
    // The copy is the session's; options_ keeps what the player chose.
    SessionSetup setup{options_, std::get<ModeInputLayout>(std::move(layout))};
    if (auto problem = PrepareOptions(setup.options.play.modeOptions))
        return std::move(*problem);
    return setup;
}

std::optional<std::vector<PlayedNote>> TaikoMode::PlayedNotes(const PatternDocument &pattern) const
{
    if (pattern.mode != Id())
        return std::nullopt;
    const auto built = MusicalTimeline::TryCreate(pattern);
    const auto *const timeline = std::get_if<MusicalTimeline>(&built);
    if (timeline == nullptr)
        return std::nullopt;
    return PlayedTaikoNotes(ResolveTaikoNotes(timeline->CompileNotes(pattern), *timeline));
}

PlayResultLoad TaikoMode::LoadResult(PlayResultSummary summary, std::string_view detail) const
{
    auto loaded = LoadTaikoResultDetail(std::move(summary), detail);
    if (auto *const problem = std::get_if<std::string>(&loaded))
        return {nullptr, std::move(*problem)};
    return {std::get<std::unique_ptr<TaikoPlayResult>>(std::move(loaded)), {}};
}

std::optional<AttemptReplay> TaikoMode::CreateAutoPlay(const PlaySession &session) const
{
    return BuildTaikoAutoPlay(session, InputLayout());
}

std::vector<ModeOptionDefinition> TaikoMode::OptionDefinitions() const
{
    return TaikoOptionDefinitions();
}

std::string_view TaikoMode::TieBreakJudgement() const noexcept
{
    return TaikoPlayResult::MaxJudgement;
}

#include "Mode/PlayGameModeFactory.h"
#include "Parsing/LoadCancellation.h"
#include "Taiko/TaikoMode.h"
#include <algorithm>
#include <array>

namespace
{
    struct ModeRegistration
    {
        std::string_view id;
        std::unique_ptr<IPlayGameMode> (*create)(PlaySessionOptions);
    };

    constexpr std::array Modes{
        ModeRegistration{"Taiko", [](PlaySessionOptions options) -> std::unique_ptr<IPlayGameMode> {
            return std::make_unique<TaikoMode>(std::move(options));
        }}
    };

    const ModeRegistration *FindMode(std::string_view id) noexcept
    {
        const auto found = std::ranges::find(Modes, id, &ModeRegistration::id);
        return found == Modes.end() ? nullptr : &*found;
    }
}

std::vector<ModeInputLayout> AvailableInputLayouts()
{
    std::vector<ModeInputLayout> layouts;
    layouts.reserve(Modes.size());
    for (const auto &mode : Modes)
        layouts.push_back(mode.create({})->InputLayout());
    return layouts;
}

bool IsSupportedPlayGameMode(std::string_view id) noexcept
{
    return FindMode(id) != nullptr;
}
std::unique_ptr<IPlayGameMode> TryCreatePlayGameMode(std::string_view id, PlaySessionOptions options)
{
    if (const auto *mode = FindMode(id))
        return mode->create(std::move(options));
    return nullptr;
}

std::vector<ModeOptionDefinition> ModeOptionDefinitions(std::string_view id)
{
    const auto mode = TryCreatePlayGameMode(id);
    return mode ? mode->OptionDefinitions() : std::vector<ModeOptionDefinition>{};
}

std::string TieBreakJudgement(std::string_view id)
{
    const auto mode = TryCreatePlayGameMode(id);
    return mode ? std::string(mode->TieBreakJudgement()) : std::string{};
}

bool CanAutoPlay(std::string_view id)
{
    const auto mode = TryCreatePlayGameMode(id);
    return mode && mode->CanAutoPlay();
}

PlayOptions PlayOptionsIn(std::string_view id, PlayOptions options)
{
    options.autoPlay = options.autoPlay && CanAutoPlay(id);
    return options;
}

std::optional<std::size_t> CountPlayableNotes(
    const PatternDocument& pattern, const EffectDocument& effects, std::stop_token stop)
{
    // A cancelled count is no count either; the caller that cancelled checks its own stop token.
    if (ChartLoadStopped(stop)) return std::nullopt;
    const auto mode = TryCreatePlayGameMode(pattern.mode);
    if (!mode) return std::nullopt;
    const auto result = mode->CreateSession(pattern, effects, stop);
    return result.Succeeded()
        ? std::optional{result.session->PlayableNoteCount()} : std::nullopt;
}

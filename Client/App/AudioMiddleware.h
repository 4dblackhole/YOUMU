#pragma once
#include "PhantomCore.h"

#include <array>
#include <cstdint>
#include <string_view>

// The sound library under the engine's audio system. Option.ini's [Audio] Middleware names one and the game reads it
// when it starts; the options panel has no control for it.
enum class AudioMiddleware : std::uint8_t
{
    Fmod,
    PhantomAudio,
};

// What Option.ini calls each, and what the engine's AudioSystem::Initialize takes to run on it.
struct AudioMiddlewareChoice
{
    AudioMiddleware value;
    std::string_view name;
    PhantomCore::AudioBackendFactory backend;
    PhantomCore::AudioClipBackendFactory clips;
};
inline constexpr std::array<AudioMiddlewareChoice, 2> AudioMiddlewareChoices{
    AudioMiddlewareChoice{AudioMiddleware::Fmod, "FMOD", &PhantomCore::CreateFmodAudioBackend,
                          &PhantomCore::CreateFmodAudioClipBackend},
    AudioMiddlewareChoice{AudioMiddleware::PhantomAudio, "PhantomAudio", &PhantomCore::CreatePhantomAudioBackend,
                          &PhantomCore::CreatePhantomAudioClipBackend}};

// The choice of a middleware: every value of the enum has one (the static_assert keeps the table in its order).
[[nodiscard]] constexpr const AudioMiddlewareChoice &ChoiceOf(const AudioMiddleware middleware) noexcept
{
    return AudioMiddlewareChoices[static_cast<std::size_t>(middleware)];
}
static_assert(ChoiceOf(AudioMiddleware::Fmod).value == AudioMiddleware::Fmod);
static_assert(ChoiceOf(AudioMiddleware::PhantomAudio).value == AudioMiddleware::PhantomAudio);

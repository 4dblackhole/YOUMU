#pragma once
#include "PhantomCore.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// The sound library under the engine's audio system. Option.ini's [Audio] Middleware names one and the game reads it
// when it starts; the options panel chooses the one of the next start.
enum class AudioMiddleware : std::uint8_t
{
    Fmod,
    PhantomAudio,
};

// The library of a first run, and of an Option.ini that names none or one the game does not know.
inline constexpr AudioMiddleware DefaultAudioMiddleware = AudioMiddleware::PhantomAudio;

// The outputs the options offer on each library, in list order.
inline constexpr std::array FmodOutputs{PhantomCore::AudioOutputBackend::Automatic, PhantomCore::AudioOutputBackend::Wasapi,
                                        PhantomCore::AudioOutputBackend::Asio};
inline constexpr std::array PhantomAudioOutputs{PhantomCore::AudioOutputBackend::Wasapi,
                                                PhantomCore::AudioOutputBackend::WasapiExclusive};

// Everything that differs between the libraries, for Option.ini, the engine's start and the options panel.
struct AudioMiddlewareChoice
{
    AudioMiddleware value;
    // Option.ini's name, and the text table's key of the name the options show.
    std::string_view name;
    std::string_view textKey;
    // What the engine's AudioSystem::Initialize takes to run on it.
    PhantomCore::AudioBackendFactory backend;
    PhantomCore::AudioClipBackendFactory clips;
    // Option.ini's key of this library's mixer buffer length, and the length of a first run. Each library keeps its
    // own: a length chosen for one says nothing of the other.
    std::string_view bufferKey;
    std::uint32_t firstBufferLength;
    // The library opens the device's own buffer when none is asked for (PhantomCore::AudioOwnDspBufferLength) and tells
    // the lengths the device takes: the options offer Default, those lengths and the device's least, and a choice
    // plays at once. Without it every length of the list is offered and the choice waits for the next start.
    bool deviceBuffers;
    std::span<const PhantomCore::AudioOutputBackend> outputs;
};
inline constexpr std::array<AudioMiddlewareChoice, 2> AudioMiddlewareChoices{
    AudioMiddlewareChoice{AudioMiddleware::Fmod, "FMOD", "Options.middlewareFmod", &PhantomCore::CreateFmodAudioBackend,
                          &PhantomCore::CreateFmodAudioClipBackend, "DspBufferLength", 256, false, FmodOutputs},
    AudioMiddlewareChoice{AudioMiddleware::PhantomAudio, "PhantomAudio", "Options.middlewarePhantomAudio",
                          &PhantomCore::CreatePhantomAudioBackend, &PhantomCore::CreatePhantomAudioClipBackend,
                          "PhantomAudioBufferLength", PhantomCore::AudioOwnDspBufferLength, true, PhantomAudioOutputs}};

// The choice of a middleware: every value of the enum has one (the static_assert keeps the table in its order).
[[nodiscard]] constexpr const AudioMiddlewareChoice &ChoiceOf(const AudioMiddleware middleware) noexcept
{
    return AudioMiddlewareChoices[static_cast<std::size_t>(middleware)];
}
static_assert(ChoiceOf(AudioMiddleware::Fmod).value == AudioMiddleware::Fmod);
static_assert(ChoiceOf(AudioMiddleware::PhantomAudio).value == AudioMiddleware::PhantomAudio);

// One mixer buffer length per library, in the table's order.
using AudioBufferLengthSet = std::array<std::uint32_t, AudioMiddlewareChoices.size()>;
[[nodiscard]] constexpr AudioBufferLengthSet FirstAudioBufferLengths() noexcept
{
    AudioBufferLengthSet lengths{};
    for (std::size_t index = 0; index < lengths.size(); ++index)
        lengths[index] = AudioMiddlewareChoices[index].firstBufferLength;
    return lengths;
}

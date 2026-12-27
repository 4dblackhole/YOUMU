#pragma once
#include "App/AudioMiddleware.h"
#include "PhantomCore.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

// The sound library of the tests that mix through one of the engine's own backends: the game's default one, or the one the environment
// variable YOUMU_TEST_AUDIO_MIDDLEWARE names by Option.ini's name (Test.ps1 -AudioMiddleware sets it). So one test
// source checks the game on either library. A name Option.ini does not know ends the test: a run on another library
// than the one asked for must not pass.
namespace test_audio_middleware
{
    // Reads the variable and tells the run's output which library it is.
    inline const AudioMiddlewareChoice &Read()
    {
        // With its end; 0 when the variable is not set. A name too long for the buffer is not one of the names.
        std::array<char, 64> name{};
        std::size_t length{};
        const bool read = getenv_s(&length, name.data(), name.size(), "YOUMU_TEST_AUDIO_MIDDLEWARE") == 0;
        const std::string_view asked = read && length == 0 ? ChoiceOf(DefaultAudioMiddleware).name : std::string_view(name.data());
        const auto choice = std::ranges::find(AudioMiddlewareChoices, asked, &AudioMiddlewareChoice::name);
        if (!read || choice == AudioMiddlewareChoices.end())
        {
            std::fputs("YOUMU_TEST_AUDIO_MIDDLEWARE must be FMOD or PhantomAudio.\n", stderr);
            std::exit(2);
        }
        std::printf("audio middleware of this run: %s\n", std::string(choice->name).c_str());
        return *choice;
    }
} // namespace test_audio_middleware

// Read once: every audio system of a run mixes on the same library, and the output names it once.
inline const AudioMiddlewareChoice &TestAudioMiddleware()
{
    static const AudioMiddlewareChoice &choice = test_audio_middleware::Read();
    return choice;
}

// For a test that starts the engine: the library's backend, and its clips unless the test gives its own.
inline void UseTestAudioMiddleware(PhantomCore::EngineConfig &config)
{
    const AudioMiddlewareChoice &middleware = TestAudioMiddleware();
    config.audioBackendFactory = middleware.backend;
    if (config.audioClipBackendFactory == nullptr)
        config.audioClipBackendFactory = middleware.clips;
}

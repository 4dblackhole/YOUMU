#include "Audio/Submodules/AudioDecode.h"

namespace
{
    constexpr std::uint64_t AnalysisLimitSeconds = 2 * 60 * 60;
}

std::optional<std::string> AppendPcm(DecodedAudio &audio, const std::span<const float> samples,
                                     const DecodedAudioConsumer &consume)
{
    if (!audio.channels || !audio.rate || samples.size() % audio.channels != 0)
        return "Audio analysis returned an invalid PCM format.";
    if (samples.empty())
        return std::nullopt;
    const auto count = samples.size() / audio.channels;
    const auto limit = static_cast<std::uint64_t>(audio.rate) * AnalysisLimitSeconds;
    if (audio.totalFrames > limit || count > limit - audio.totalFrames)
        return "Audio exceeds the two-hour editor analysis limit.";
    audio.samples.insert(audio.samples.end(), samples.begin(), samples.end());
    audio.totalFrames += count;
    consume(audio);
    return std::nullopt;
}

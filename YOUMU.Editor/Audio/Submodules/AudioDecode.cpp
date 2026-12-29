#include "Audio/Submodules/AudioDecode.h"
#include <algorithm>

namespace
{
    constexpr std::uint64_t AnalysisLimitSeconds = 2 * 60 * 60;
    // A stated length is taken once this share of it (one in four) has decoded.
    constexpr std::size_t DecodedShareBeforeReserve = 4;
    // Room past the stated length, as a share of it, so a source that holds a little more does not grow again.
    constexpr std::uint64_t ReserveMarginShare = 128;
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

std::size_t PcmSamplesToReserve(const std::size_t decoded, const std::uint64_t statedFrames,
                                const std::uint32_t channels, const std::uint32_t rate) noexcept
{
    const auto frames = std::min(statedFrames, static_cast<std::uint64_t>(rate) * AnalysisLimitSeconds);
    const auto room = static_cast<std::size_t>((frames + frames / ReserveMarginShare) * channels);
    return decoded >= room / DecodedShareBeforeReserve ? room : 0;
}

#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <stop_token>
#include <vector>

struct DecodedAudio
{
    std::uint32_t channels{}, rate{};
    std::vector<float> samples;
    std::size_t firstFrame{}, totalFrames{};
};
using DecodedAudioConsumer = std::function<void(DecodedAudio &)>;

// The analyzer consumes completed windows and removes old samples from this
// rolling buffer. Decoders only append interleaved frames and advance its total.
// A block that does not fit the buffer's format, or audio longer than the editor analyses, is refused with the reason
// and appends nothing.
[[nodiscard]] std::optional<std::string> AppendPcm(DecodedAudio &audio, std::span<const float> samples,
                                                   const DecodedAudioConsumer &consume);

// The room to reserve for a source's retained samples once `decoded` of them (interleaved) have arrived, from the
// length its file states (0 frames: none). 0 while there is no length to go by or too little has decoded to take it:
// a wrong length never reserves more than about four times what the source holds. A stated length past the analysis
// limit counts as the limit.
[[nodiscard]] std::size_t PcmSamplesToReserve(std::size_t decoded, std::uint64_t statedFrames, std::uint32_t channels,
                                              std::uint32_t rate) noexcept;

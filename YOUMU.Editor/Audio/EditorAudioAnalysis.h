#pragma once
#include <array>
#include <cstddef>
#include <filesystem>
#include <cstdint>
#include <functional>
#include <memory>
#include <compare>
#include <span>
#include <optional>
#include <stop_token>
#include <string>
#include <variant>
#include <vector>

inline constexpr std::size_t SpectrumBandCount = 96;
inline constexpr float SpectrumFloorDb = -90.0F;
struct SpectrumFrame
{
    float peak{};
    float minimum{}, maximum{};
    std::array<float, SpectrumBandCount> bands{};
};
struct WaveformPeak
{
    float minimum{}, maximum{};
};
struct AudioPcm
{
    std::uint32_t channels{}, sampleRate{};
    std::vector<float> samples;
    // Level zero summarizes 64 sample frames; each next level groups four blocks.
    std::vector<std::vector<WaveformPeak>> waveform;
};
struct SpectrumRegion
{
    double begin{}, seconds{};
    std::size_t columns{}, bands{};
    double minimumHz{20}, maximumHz{20'000};
    auto operator<=>(const SpectrumRegion &) const = default;
};
inline constexpr std::uint8_t SpectrumLevelMaximum = 255;
struct SpectrumTile
{
    std::size_t columns{}, bands{};
    // Column-major. 0 is SpectrumFloorDb and SpectrumLevelMaximum is 0 dB.
    std::vector<std::uint8_t> levels;
};
struct AudioAnalysis
{
    double secondsPerFrame{};
    double durationSeconds{};
    unsigned int sampleRate{};
    double minimumFrequencyHz{20}, maximumFrequencyHz{};
    std::vector<SpectrumFrame> frames;
    // The decoded source, owned by this analysis; the batch that holds the analysis is what gets shared.
    std::unique_ptr<const AudioPcm> pcm;
};
using PcmConsumer = std::function<void(std::uint32_t channels, std::uint32_t sampleRate,
                                       std::span<const float> samples)>;
// The host's decoder. A source that cannot be opened (missing, locked, no access) or whose data does not decode is
// expected: the reader returns the reason, for an unopened source without calling the consumer.
using PcmReader = std::function<std::optional<std::string>(const std::filesystem::path&, std::stop_token,
                                                           const PcmConsumer&)>;
// Source decoding is supplied by the host; this domain owns only PCM/FFT. A source that cannot be opened returns the
// reader's reason, as does PCM this analysis refuses (no or changing format, longer than two hours); a cancelled
// analysis returns an empty AudioAnalysis.
// `statedFrames` is the length the source's file states (0: none). It only reserves the retained PCM ahead
// (PcmSamplesToReserve): the analysis is the same whatever it says.
std::variant<AudioAnalysis, std::string> AnalyzeAudio(const std::filesystem::path &path, std::stop_token stop,
                                                      const PcmReader &read, std::uint64_t statedFrames = 0);

// Queries original sample extrema through the multiresolution peak pyramid. An empty viewport (no time, no or too many
// columns) has no peaks.
std::vector<WaveformPeak> BuildAudioWaveform(const AudioPcm &, double begin, double seconds, std::size_t columns);
// Reanalyzes the requested pixel grid from PCM. The FFT window follows the grid:
// about four columns long, but at least four periods of each band's frequency,
// so a closer view shows attacks more sharply. Multiple offset clips may be
// max-pooled into the same tile without cancelling opposite stereo phases. An invalid viewport adds nothing.
void AccumulateAudioSpectrum(SpectrumTile &, const AudioPcm &, const SpectrumRegion &,
                             double offset, std::stop_token);
// The same for one clip at each of `offsets` (every place a sound plays in the tile): the windows analysed on the
// clip's own grid are analysed once for all of them, and the tile is the same as from one call per offset.
void AccumulateAudioSpectrum(SpectrumTile &, const AudioPcm &, const SpectrumRegion &,
                             std::span<const double> offsets, std::stop_token);

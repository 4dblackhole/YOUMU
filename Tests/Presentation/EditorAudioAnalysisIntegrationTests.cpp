#include "PhantomCore.h"
#include "EditorAudioAnalysisIntegrationTests.h"
#include "../Rhythm/Submodules/TestSupport.h"
#include "EditorScene/Submodules/EditorAnalysisController.h"
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

using namespace PhantomCore;

namespace
{
    using tests::Require;
    using tests::TemporaryDirectory;
    // The fixtures exist; a reason means the test itself is broken.
    AudioAnalysis Analyzed(std::variant<AudioAnalysis, std::string> analyzed)
    {
        if (const std::string *const unopened = std::get_if<std::string>(&analyzed))
            throw std::runtime_error("Analysis source could not be opened: " + *unopened);
        return std::get<AudioAnalysis>(std::move(analyzed));
    }
    void VerifyToneAnalysis(const AudioAnalysis &analysis)
    {
        Require(analysis.sampleRate == 48'000 && analysis.frames.size() == 100 &&
                    std::abs(analysis.durationSeconds - 1) < 1e-9,
                "Analysis must retain the PCM sample rate and exact duration.");
        const auto &frame = analysis.frames[30];
        const auto strongest = std::ranges::max_element(frame.bands);
        const auto band = std::distance(frame.bands.begin(), strongest);
        const double frequency =
            analysis.minimumFrequencyHz *
            std::pow(analysis.maximumFrequencyHz / analysis.minimumFrequencyHz,
                     (static_cast<double>(band) + .5) / static_cast<double>(frame.bands.size()));
        const float db = SpectrumFloorDb * (1 - *strongest);
        Require(std::abs(frequency - 1000) < 80 && db > -9 && db < -4,
                "A half-scale 1 kHz stereo tone must stay visible at about -6 dBFS, even "
                "when its channels have opposite phases.");
        Require(frame.minimum < -.49F && frame.maximum > .49F,
                "A half-scale 1 kHz stereo tone must stay visible at about -6 dBFS, even "
                "when its channels have opposite phases.");
        Require(std::ranges::all_of(analysis.frames[90].bands, [](float level) { return level < .001F; }) &&
                    analysis.frames[90].peak < .0001F,
                "Silence must remain at the spectrum floor without a false waveform.");
    }

    void TestStereoSpectrumFrequencyAndLevel()
    {
        TemporaryDirectory directory("youmu-spectrum");
        const auto path = directory.Path() / "opposite-phase.wav";
        std::ofstream wav(path, std::ios::binary);
        const auto integer = [&](std::uint32_t value, int bytes)
        {
            for (int byte = 0; byte < bytes; ++byte)
                wav.put(static_cast<char>((value >> (8 * byte)) & 255));
        };
        constexpr std::uint32_t rate = 48'000, dataBytes = rate * 2 * 2;
        wav.write("RIFF", 4);
        integer(36 + dataBytes, 4);
        wav.write("WAVEfmt ", 8);
        integer(16, 4);
        integer(1, 2);
        integer(2, 2);
        integer(rate, 4);
        integer(rate * 4, 4);
        integer(4, 2);
        integer(16, 2);
        wav.write("data", 4);
        integer(dataBytes, 4);
        for (std::uint32_t sample = 0; sample < rate; ++sample)
        {
            const auto amplitude = sample < rate * 7 / 10
                                       ? static_cast<std::int16_t>(std::lround(
                                             16384 * std::sin(2 * std::numbers::pi * 1000 * sample / rate)))
                                       : std::int16_t{0};
            integer(static_cast<std::uint16_t>(amplitude), 2);
            integer(static_cast<std::uint16_t>(-amplitude), 2);
        }
        wav.close();
        VerifyToneAnalysis(Analyzed(AnalyzeAudio(path, {}, TryDecodeAudioPcm)));
    }

    void TestVorbisAnalysis()
    {
        const auto fixture =
            std::filesystem::path(__FILE__).parent_path().parent_path() / "Rhythm/Fixtures/Audio/OppositePhase.ogg";
        VerifyToneAnalysis(Analyzed(AnalyzeAudio(fixture, {}, TryDecodeAudioPcm)));
        TemporaryDirectory directory("youmu-vorbis");
        for (const auto *name : {L"음원 解析.OGG", L"renamed.mp3"})
        {
            const auto path = directory.Path() / name;
            std::filesystem::copy_file(fixture, path);
            VerifyToneAnalysis(Analyzed(AnalyzeAudio(path, {}, TryDecodeAudioPcm)));
        }

        std::stop_source cancellation;
        cancellation.request_stop();
        Require(Analyzed(AnalyzeAudio(fixture, cancellation.get_token(), TryDecodeAudioPcm)).frames.empty(),
                "An already-cancelled analysis must not open or decode the file.");
        std::stop_source inFlight;
        std::size_t frames{};
        const auto stopped = TryDecodeAudioPcm(fixture, inFlight.get_token(),
            [&](std::uint32_t channels, std::uint32_t, std::span<const float> samples)
            {
                frames += samples.size() / channels;
                if (!samples.empty())
                    inFlight.request_stop();
            });
        Require(!stopped && frames > 0 && frames <= 4096,
                "Vorbis decoding must observe cancellation between bounded PCM chunks.");

        const auto broken = directory.Path() / "truncated.ogg";
        {
            std::ifstream input(fixture, std::ios::binary);
            std::array<char, 32> header{};
            input.read(header.data(), static_cast<std::streamsize>(header.size()));
            std::ofstream output(broken, std::ios::binary);
            output.write(header.data(), static_cast<std::streamsize>(header.size()));
        }
        const auto truncated = AnalyzeAudio(broken, {}, TryDecodeAudioPcm);
        const std::string *const rejected = std::get_if<std::string>(&truncated);
        Require(rejected != nullptr && rejected->find("Ogg Vorbis") != std::string::npos,
                "A truncated Ogg stream must be returned as its decoder failure, not thrown.");
        const auto missing = AnalyzeAudio(directory.Path() / "missing.ogg", {}, TryDecodeAudioPcm);
        Require(std::holds_alternative<std::string>(missing),
                "A source that cannot be opened must be returned as a reason, not thrown.");
    }

    // The editor's own analysis of a file, against one that was told no length.
    AudioAnalysis SameAsUnsized(const std::filesystem::path &path, std::size_t &unsizedRoom)
    {
        auto sized = Analyzed(AnalyzeAudioFile(path, {}));
        const auto unsized = Analyzed(AnalyzeAudio(path, {}, TryDecodeAudioPcm));
        tests::RequireSameAnalysis(sized, unsized, "The stated length must not change the analysis: " + path.string());
        unsizedRoom = unsized.pcm->samples.capacity();
        return sized;
    }

    // Ogg Vorbis and MP3 state their length, which the retained PCM is reserved from; a file cut short can state more
    // than it holds, and a WAV is read whole, so no length is known for it.
    void TestStatedLengths(const std::filesystem::path &shippedAudio, const std::filesystem::path &soundsRoot)
    {
        std::size_t unsizedRoom{};
        const auto fixture =
            std::filesystem::path(__FILE__).parent_path().parent_path() / "Rhythm/Fixtures/Audio/OppositePhase.ogg";
        for (const auto &path : {fixture, shippedAudio})
        {
            const auto sized = SameAsUnsized(path, unsizedRoom);
            const auto samples = sized.pcm->samples.size();
            Require(sized.pcm->samples.capacity() <= samples + samples / 64,
                    "A stated length must reserve about the sound's own samples: " + path.string());
        }

        TemporaryDirectory directory("youmu-cut-short");
        const auto cut = directory.Path() / "cut.mp3";
        std::filesystem::copy_file(shippedAudio, cut);
        std::filesystem::resize_file(cut, std::filesystem::file_size(cut) / 2);
        const auto half = SameAsUnsized(cut, unsizedRoom);
        Require(half.pcm->samples.capacity() <= half.pcm->samples.size() + half.pcm->samples.size() / 8,
                "A file cut short must not keep the room of its full length.");

        if (std::filesystem::is_directory(soundsRoot))
            for (const auto *name : {"don.wav", "kat.wav", "bigdon.wav", "bigkat.wav"})
            {
                const auto hit = SameAsUnsized(soundsRoot / name, unsizedRoom);
                Require(hit.pcm->samples.capacity() <= unsizedRoom,
                        "A hit sound must not reserve more than its own decoding needs.");
            }
    }
} // namespace

void RunEditorAudioAnalysisIntegrationTests(const std::filesystem::path &shippedAudio,
                                            const std::filesystem::path &defaultSkin)
{
    TestStereoSpectrumFrequencyAndLevel();
    TestVorbisAnalysis();
    Require(std::filesystem::is_regular_file(shippedAudio), "Audio analysis requires the shipped song audio.");
    const auto analysis = Analyzed(AnalyzeAudio(shippedAudio, {}, TryDecodeAudioPcm));
    Require(analysis.durationSeconds > 1 && analysis.frames.size() > 100 &&
                std::ranges::any_of(analysis.frames, [](const auto &f) { return f.peak > 0.01F; }),
            "The built-in song's audio must decode into real waveform/spectrum data.");
    Require(std::ranges::any_of(
                analysis.frames, [](const auto &frame)
                { return std::ranges::any_of(frame.bands, [](const float level) { return level > .06F; }); }),
            "The built-in song's audio must produce visible music spectrum bands.");
    const auto soundsRoot = defaultSkin / "HitSounds/TaikoMode";
    if (std::filesystem::is_directory(soundsRoot))
        for (const auto *name : {"don.wav", "kat.wav", "bigdon.wav", "bigkat.wav"})
        {
            const auto hit = Analyzed(AnalyzeAudio(soundsRoot / name, {}, TryDecodeAudioPcm));
            Require(!hit.frames.empty() &&
                        std::ranges::any_of(
                            hit.frames, [](const auto &frame)
                            { return std::ranges::any_of(frame.bands, [](float value) { return value > .1F; }); }),
                    "Every default hit sound must produce a non-empty real FFT "
                    "spectrum.");
        }
    TestStatedLengths(shippedAudio, soundsRoot);
}

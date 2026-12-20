#pragma once
#include "PhantomCore.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The engine audio interfaces as the presentation tests stand them in, in one place: when an engine signature
// changes, these bases change and a test changes only where it overrides that call.
// Every pure virtual has a neutral answer: no sound output, 48 kHz with 256 x 4 buffers, settings and buses refused
// without a reason, voices that play until stopped and accept every change. A test overrides only what it checks
// or injects. The calls a test may need to see (state changes, plays, buses) are counted where the base answers
// them, so a call that reached a neutral default is still visible; an override answers its own call and the count
// stays as it was.

// The calls TestAudioBackend answered itself.
struct TestAudioBackendCalls
{
    std::size_t outputChanges{};
    std::size_t driverChanges{};
    std::size_t sampleRateChanges{};
    std::size_t bufferChanges{};
    std::size_t buses{};
};

class TestAudioBackend : public PhantomCore::IAudioBackend
{
  public:
    static constexpr int SampleRateHz = 48000;
    static constexpr std::uint32_t BufferLength = 256;
    static constexpr int BufferCount = 4;

    std::optional<std::string> Initialize(const PhantomCore::AudioConfig &) override { return std::nullopt; }
    void Update() override {}
    void Shutdown() noexcept override {}
    std::string_view Name() const noexcept override { return "Test"; }
    PhantomCore::AudioOutputBackend RequestedOutput() const noexcept override
    {
        return PhantomCore::AudioOutputBackend::NoSound;
    }
    PhantomCore::AudioOutputBackend ActiveOutput() const noexcept override { return RequestedOutput(); }
    std::optional<std::string> SetOutputBackend(PhantomCore::AudioOutputBackend) override
    {
        ++calls_.outputChanges;
        return std::string{};
    }
    int DriverCount() const noexcept override { return 0; }
    const std::vector<PhantomCore::AudioDeviceInfo> &OutputDrivers() const noexcept override { return noDevices_; }
    std::optional<int> ActiveDriverIndex() const noexcept override { return std::nullopt; }
    std::optional<std::string> SetOutputDriver(int) override
    {
        ++calls_.driverChanges;
        return std::string{};
    }
    std::optional<int> RequestedSampleRate() const noexcept override { return SampleRateHz; }
    int SampleRate() const noexcept override { return SampleRateHz; }
    std::uint32_t DspBufferLength() const noexcept override { return BufferLength; }
    int DspBufferCount() const noexcept override { return BufferCount; }
    double EstimatedDspLatencyMilliseconds() const noexcept override { return 0; }
    std::optional<std::string> SetSampleRate(int) override
    {
        ++calls_.sampleRateChanges;
        return std::string{};
    }
    std::optional<std::string> SetDspBufferSize(std::uint32_t, int) override
    {
        ++calls_.bufferChanges;
        return std::string{};
    }
    std::uint64_t DspClock() const noexcept override { return 0; }
    std::variant<std::unique_ptr<PhantomCore::IAudioBusBackend>, std::string> CreateBus(
        std::string_view, PhantomCore::IAudioBusBackend *) override
    {
        ++calls_.buses;
        return std::string{};
    }

    [[nodiscard]] const TestAudioBackendCalls &Calls() const noexcept { return calls_; }

  private:
    std::vector<PhantomCore::AudioDeviceInfo> noDevices_;
    TestAudioBackendCalls calls_;
};

// The calls TestAudioVoice answered itself.
struct TestAudioVoiceCalls
{
    std::size_t restarts{};
    std::size_t stops{};
    std::size_t pauseChanges{};
    std::size_t volumeChanges{};
    std::size_t pitchChanges{};
    std::size_t delayChanges{};
};

// Plays from its creation until Stop; every change succeeds.
class TestAudioVoice : public PhantomCore::IAudioVoiceBackend
{
  public:
    bool IsPlaying() const noexcept override { return playing_; }
    std::optional<std::string> Restart(const PhantomCore::AudioPlaybackSettings &,
                                       PhantomCore::IAudioBusBackend *) override
    {
        ++calls_.restarts;
        return std::nullopt;
    }
    std::optional<std::string> Stop() override
    {
        ++calls_.stops;
        playing_ = false;
        return std::nullopt;
    }
    std::optional<std::string> SetPaused(bool) override
    {
        ++calls_.pauseChanges;
        return std::nullopt;
    }
    std::optional<std::string> SetVolume(float) override
    {
        ++calls_.volumeChanges;
        return std::nullopt;
    }
    std::optional<std::string> SetPitch(float) override
    {
        ++calls_.pitchChanges;
        return std::nullopt;
    }
    std::optional<std::string> SetDelay(std::uint64_t, std::optional<std::uint64_t>) override
    {
        ++calls_.delayChanges;
        return std::nullopt;
    }

    [[nodiscard]] const TestAudioVoiceCalls &Calls() const noexcept { return calls_; }

  private:
    bool playing_{true};
    TestAudioVoiceCalls calls_;
};

// Ready at once with the duration it was made with; Play is refused without a reason and counted.
class TestAudioClip : public PhantomCore::IAudioClipBackend
{
  public:
    explicit TestAudioClip(const std::uint64_t durationMicroseconds = 0) noexcept
        : durationMicroseconds_(durationMicroseconds)
    {
    }
    std::variant<std::uint64_t, std::string> GetDurationMicroseconds() const override
    {
        return durationMicroseconds_;
    }
    std::variant<std::unique_ptr<PhantomCore::IAudioVoiceBackend>, std::string> Play(
        const PhantomCore::AudioPlaybackSettings &, PhantomCore::IAudioBusBackend *) override
    {
        ++plays_;
        return std::string{};
    }

    [[nodiscard]] std::size_t Plays() const noexcept { return plays_; }

  private:
    std::uint64_t durationMicroseconds_;
    std::size_t plays_{};
};

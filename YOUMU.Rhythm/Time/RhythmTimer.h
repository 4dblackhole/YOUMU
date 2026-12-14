#pragma once

#include "Common/RhythmTypes.h"

#include <cstdint>
#include <optional>

class RhythmTimer final
{
public:
    enum class State : std::uint8_t
    {
        Stopped,
        Running,
        Paused,
    };

    // Accelerate (0.5 to 2) times a replay's speed (0.25 to 2).
    static constexpr double MinimumPlaybackRate = 0.125, MaximumPlaybackRate = 4.0;

    void Start(
        std::int64_t performanceCounterTicks,
        std::int64_t performanceCounterFrequency,
        RhythmTime timelinePosition = RhythmTime::zero(),
        double playbackRate = 1.0);
    void Stop() noexcept;
    void Pause(std::int64_t performanceCounterTicks);
    void Resume(std::int64_t performanceCounterTicks);
    void Seek(
        RhythmTime timelinePosition,
        std::int64_t performanceCounterTicks) noexcept;
    // Moves the whole timeline by `delta` against both the QPC and the DSP
    // mapping: every instant reads `delta` later in rhythm time afterwards.
    // Audio already scheduled on the DSP clock keeps its physical time.
    void ShiftTimeline(RhythmDuration delta) noexcept;

    [[nodiscard]] State CurrentState() const noexcept;
    [[nodiscard]] RhythmTime Now(
        std::int64_t performanceCounterTicks) const noexcept;

    // Establishes the single mapping between rhythm time and the audio
    // backend's DSP clock. Music, BMS sounds and hitsounds all use it.
    void AnchorDspClock(
        RhythmTime timelinePosition,
        std::uint64_t dspClock,
        int sampleRate) noexcept;
    [[nodiscard]] bool HasDspAnchor() const noexcept;
    [[nodiscard]] std::uint64_t ToDspClock(
        RhythmTime timelinePosition) const noexcept;
    [[nodiscard]] RhythmTime FromDspClock(
        std::uint64_t dspClock) const noexcept;

private:
    // One instant on both clocks and the DSP sample rate (positive).
    struct DspAnchor
    {
        RhythmTime timelinePosition{};
        std::uint64_t clock{};
        int sampleRate{};
    };

    [[nodiscard]] RhythmDuration ElapsedSinceAnchor(
        std::int64_t performanceCounterTicks) const noexcept;

    double playbackRate_{1.0};
    State state_{State::Stopped};
    RhythmTime timelineAnchor_{};
    std::int64_t counterAnchor_{};
    std::int64_t counterFrequency_{};

    // Empty until AnchorDspClock receives a positive sample rate.
    std::optional<DspAnchor> dspAnchor_;
};

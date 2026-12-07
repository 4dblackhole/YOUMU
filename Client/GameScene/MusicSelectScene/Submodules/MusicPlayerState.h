#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Transport of the one song the title player and the game song select share.
// It holds no audio: the preview controller mirrors it onto an engine voice and
// advances the position by elapsed playback time.
enum class MusicTransport : std::uint8_t
{
    Stopped,
    Playing,
    Paused,
};

class MusicPlayerState final
{
  public:
    // Past this point the previous-song key restarts the current song instead.
    static constexpr std::uint64_t PreviousRestartMicroseconds = 3'000'000;
    static constexpr std::uint64_t MicrosecondsPerMillisecond = 1'000;

    // A new song starts playing from its beginning; its length is unknown until opened.
    void BeginTrack() noexcept;
    void Play() noexcept;
    void Pause() noexcept;
    void TogglePlay() noexcept;
    // Stop pauses and rewinds, unlike Pause, which keeps the position.
    void Stop() noexcept;
    void Seek(std::uint64_t positionMicroseconds) noexcept;
    void Advance(double seconds) noexcept;
    void SetDuration(std::optional<std::uint64_t> durationMicroseconds) noexcept;

    [[nodiscard]] MusicTransport Transport() const noexcept { return transport_; }
    [[nodiscard]] bool IsPlaying() const noexcept { return transport_ == MusicTransport::Playing; }
    [[nodiscard]] std::uint64_t PositionMicroseconds() const noexcept { return position_; }
    [[nodiscard]] std::optional<std::uint64_t> DurationMicroseconds() const noexcept { return duration_; }
    [[nodiscard]] bool PreviousRestartsTrack() const noexcept { return position_ > PreviousRestartMicroseconds; }
    // The last position a voice can start at: the length less the margin the audio backend keeps; empty while the
    // length is unknown.
    [[nodiscard]] std::optional<std::uint64_t> LastStartMicroseconds() const noexcept;

  private:
    [[nodiscard]] std::uint64_t ClampToTrack(std::uint64_t position) const noexcept;

    MusicTransport transport_{MusicTransport::Stopped};
    std::uint64_t position_{};
    std::optional<std::uint64_t> duration_;
};

// The visible position after stepping through a playlist of count songs; the ends wrap around.
[[nodiscard]] std::optional<std::size_t> StepPlaylist(std::size_t count, std::size_t current, int delta) noexcept;

// The same step over the songs that have a sound (one flag per visible song); empty when none has one.
[[nodiscard]] std::optional<std::size_t> StepAudiblePlaylist(const std::vector<bool> &audible, std::size_t current,
                                                             int delta);

// Where a chart's song select preview starts, from its YMP Preview Time (ms): 0 without one. A time too large to hold
// in microseconds stays the largest one, which lies past any song's end.
[[nodiscard]] std::uint64_t PreviewStartMicroseconds(std::optional<std::int64_t> previewMilliseconds) noexcept;

// m:ss for the player's elapsed time and length; minutes keep counting past an hour.
[[nodiscard]] std::wstring FormatPlayerTime(std::uint64_t microseconds);

#pragma once
#include "TestSupport.h"

namespace tests
{
    // Writes a Taiko chart by microseconds: at 120 BPM a whole note is 2 s, so every microsecond is an exact position.
    class ChartBuilder final
    {
      public:
        ChartBuilder()
        {
            pattern_.mode = "Taiko";
            pattern_.baseBpm = 120;
            pattern_.judgementLevel = 50;
        }
        [[nodiscard]] static MusicalPosition PositionAt(const RhythmTime time)
        {
            constexpr std::int64_t MeasureMicroseconds = 2'000'000;
            return {time.count() / MeasureMicroseconds, {time.count() % MeasureMicroseconds, MeasureMicroseconds}};
        }
        ChartBuilder &Tap(const TaikoNoteType type, const RhythmTime at)
        {
            return Add(type, TaikoPatternAction::Down, at, {});
        }
        ChartBuilder &Head(const TaikoNoteType type, const RhythmTime at, std::vector<std::string> extra)
        {
            return Add(type, TaikoPatternAction::LongNoteStart, at, std::move(extra));
        }
        ChartBuilder &Tail(const TaikoNoteType type, const RhythmTime at)
        {
            return Add(type, TaikoPatternAction::LongNoteEnd, at, {});
        }
        ChartBuilder &Long(const TaikoNoteType type, const RhythmTime from, const RhythmTime to,
                           std::vector<std::string> extra)
        {
            return Head(type, from, std::move(extra)).Tail(type, to);
        }
        ChartBuilder &Delay(const RhythmTime at, const double milliseconds)
        {
            pattern_.timing.push_back({PositionAt(at), TimingDirectiveType::DelayMilliseconds, milliseconds});
            return *this;
        }
        [[nodiscard]] const PatternDocument &Pattern() const noexcept { return pattern_; }

      private:
        ChartBuilder &Add(const TaikoNoteType type, const TaikoPatternAction action, const RhythmTime at,
                          std::vector<std::string> extra)
        {
            pattern_.notes.push_back({.position = PositionAt(at),
                                      .keyType = static_cast<int>(type),
                                      .actionType = static_cast<int>(action),
                                      .extraData = std::move(extra),
                                      .sourceOrder = pattern_.notes.size()});
            return *this;
        }
        PatternDocument pattern_;
    };
} // namespace tests

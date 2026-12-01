#pragma once
#include "Gauge/HpGaugeKind.h"
#include "Judgement/JudgeLevel.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

// Value snapshot for one attempt. No option mutates a source chart.
struct PlayOptions
{
    enum class ScrollUnit
    {
        Multiplier,
        Bpm
    };
    ScrollUnit scrollUnit{ScrollUnit::Multiplier};
    double scrollSpeed{1.0};
    bool ignoreScrollEffects{};
    bool metronome{};
    bool mirror{};
    bool random{};
    std::uint64_t randomSeed{};
    double randomAttemptProbability{1.0};
    // Accelerate is a multiplier (0.5..2), or with the Bpm unit a target BPM that each chart turns into a
    // multiplier against its base BPM (AccelerateMultiplier). The play session keeps only the multiplier.
    ScrollUnit accelerateUnit{ScrollUnit::Multiplier};
    double accelerate{1.0};
    static constexpr double MinimumAccelerate = 0.5, MaximumAccelerate = 2.0;
    bool preserveMusicPitch{};
    bool preserveHitSoundPitch{true};
    std::optional<JudgeLevel> judgeLevel;
    HpGaugeKind hpGauge{HpGaugeKind::Default};
    // Taiko: how many of each column's assigned keys play, counted in slot order from the primary key
    // (LimitKeysPerBinding). The other assigned keys do nothing during the attempt.
    int maxStrokes{2};
    static constexpr int MinimumStrokes = 1, MaximumStrokes = 4;

    // Why these options cannot be played, or nothing when they can. A player's typed values may fail this;
    // Validate throws the same message for code that requires valid options.
    [[nodiscard]] std::optional<std::string> Problem() const
    {
        const bool knownUnit = scrollUnit == ScrollUnit::Multiplier || scrollUnit == ScrollUnit::Bpm;
        const bool validScroll = knownUnit && std::isfinite(scrollSpeed) && scrollSpeed > 0;
        const bool validProbability =
            std::isfinite(randomAttemptProbability) && randomAttemptProbability >= 0 && randomAttemptProbability <= 1;
        const bool bpmAccelerate = accelerateUnit == ScrollUnit::Bpm;
        const bool knownAccelerateUnit = bpmAccelerate || accelerateUnit == ScrollUnit::Multiplier;
        const bool multiplierInRange = accelerate >= MinimumAccelerate && accelerate <= MaximumAccelerate;
        const bool accelerateInRange = bpmAccelerate ? accelerate > 0 : multiplierInRange;
        const bool validAccelerate = knownAccelerateUnit && std::isfinite(accelerate) && accelerateInRange;
        if (!validScroll || !validProbability || !validAccelerate)
            return "Invalid play options: positive scroll speed, probability 0..1, Accelerate "
                   "0.5..2 (or a positive target BPM) required.";
        if (FindHpGauge(hpGauge) == nullptr)
            return "Invalid play options: unknown HP gauge.";
        if (maxStrokes < MinimumStrokes || maxStrokes > MaximumStrokes)
            return "Invalid play options: max strokes 1..4 required.";
        return std::nullopt;
    }
    void Validate() const
    {
        if (auto problem = Problem())
            throw std::invalid_argument(*problem);
    }
    // The Accelerate multiplier for a chart. A target BPM is divided by the chart's base BPM and kept within
    // 0.5..2x, the range a multiplier may take.
    double AccelerateMultiplier(double baseBpm) const
    {
        Validate();
        if (accelerateUnit != ScrollUnit::Bpm)
            return accelerate;
        const double ratio = accelerate / baseBpm;
        if (!std::isfinite(ratio) || ratio <= 0)
            throw std::invalid_argument("Accelerate BPM cannot be represented for this chart.");
        return std::clamp(ratio, MinimumAccelerate, MaximumAccelerate);
    }
    double ScrollMultiplier(double baseBpm) const
    {
        Validate();
        const double value = scrollUnit == ScrollUnit::Bpm ? scrollSpeed / baseBpm : scrollSpeed;
        if (!std::isfinite(value) || value <= 0)
            throw std::invalid_argument("Scroll speed cannot be represented for this chart.");
        return value;
    }
};

#pragma once
// Here, not in a .cpp as ContractFailure.h asks: the checks below are inline in this header-only type.
#include "Contract/ContractFailure.h"
#include "Gauge/IHpGaugeSet.h"
#include "Judgement/JudgeLevel.h"
#include "Mode/ModeOptions.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

// Random sides. The probability, like the seed beside it (ChosenPlayOptions), keeps its value while it is off, so
// switching it on again brings them back (user decision 12-03).
struct RandomOption
{
    bool enabled{};
    double attemptProbability{1.0};
};

// Every play option but the Random seed, which only a play always has (PlayOptions) and a player may leave open
// (ChosenPlayOptions). What reads no seed takes this. No option mutates a source chart.
struct PlayOptionValues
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
    RandomOption random;
    // Accelerate is a multiplier (0.5..2), or with the Bpm unit a target BPM that each chart turns into a
    // multiplier against its base BPM (AccelerateMultiplier). The play session keeps only the multiplier.
    ScrollUnit accelerateUnit{ScrollUnit::Multiplier};
    double accelerate{1.0};
    static constexpr double MinimumAccelerate = 0.5, MaximumAccelerate = 2.0;
    bool preserveMusicPitch{};
    bool preserveHitSoundPitch{true};
    std::optional<JudgeLevel> judgeLevel;
    HpGaugeKind hpGauge{DefaultHpGauge()};
    // The mode plays the chart itself (Mode/Replay/AutoPlay.h) and nothing of it is saved, so a record never holds
    // this. Off in a session of a mode that cannot (PlayOptionsIn).
    bool autoPlay{};
    // Options a game mode declares for itself (IPlayGameMode::OptionDefinitions), such as Taiko's max strokes, by
    // key. The mode checks them against its definitions and fills its defaults (IPlayGameMode::PrepareOptions).
    ModeOptionValues modeOptions;

    // Why these options cannot be played, or nothing when they can. A player's typed values may fail this;
    // Validate ends the process with the same message for code that requires valid options (FailContract). Mode options
    // are the mode's to check.
    [[nodiscard]] std::optional<std::string> Problem() const
    {
        const bool knownUnit = scrollUnit == ScrollUnit::Multiplier || scrollUnit == ScrollUnit::Bpm;
        const bool validScroll = knownUnit && std::isfinite(scrollSpeed) && scrollSpeed > 0;
        const bool validProbability =
            std::isfinite(random.attemptProbability) && random.attemptProbability >= 0 && random.attemptProbability <= 1;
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
        return std::nullopt;
    }
    // For options a caller already checked with Problem (the play setup, a stored record); one it did not check is a
    // bug.
    void Validate() const
    {
        if (auto problem = Problem())
            FailContract(*problem);
    }
    // The Accelerate multiplier for a chart. A target BPM is divided by the chart's base BPM and kept within
    // 0.5..2x, the range a multiplier may take.
    double AccelerateMultiplier(double baseBpm) const
    {
        Validate();
        // A target BPM is at least 1 (the panel's range) and a base BPM is positive and finite (the parser), so the
        // ratio is too.
        const auto multiplier = AccelerateMultiplier(accelerateUnit, accelerate, baseBpm);
        if (!multiplier)
            FailContract("Accelerate BPM cannot be represented for this chart.");
        return *multiplier;
    }
    // The same for values that are not in options; nothing where the target BPM gives no ratio.
    [[nodiscard]] static std::optional<double> AccelerateMultiplier(const ScrollUnit unit, const double value,
                                                                    const double baseBpm)
    {
        if (unit != ScrollUnit::Bpm)
            return value;
        const double ratio = value / baseBpm;
        if (!std::isfinite(ratio) || ratio <= 0)
            return std::nullopt;
        return std::clamp(ratio, MinimumAccelerate, MaximumAccelerate);
    }
    // Why a chart has no ScrollMultiplier: its base BPM is so small or so large that a scroll speed in BPM gives a
    // ratio that is not finite or is 0 (Base BPM 1e-306 with 9999 BPM). The session build reports it as the chart's
    // load error.
    static constexpr std::string_view UnrepresentableScroll = "Scroll speed cannot be represented for this chart.";
    // The note scroll multiplier for a chart, or none when it is not positive and finite (UnrepresentableScroll).
    [[nodiscard]] std::optional<double> ScrollMultiplier(double baseBpm) const
    {
        Validate();
        const double value = scrollUnit == ScrollUnit::Bpm ? scrollSpeed / baseBpm : scrollSpeed;
        if (!std::isfinite(value) || value <= 0)
            return std::nullopt;
        return value;
    }
};

// The options of one attempt: its session, result, record and replay. Its seed is always the one it plays with.
struct PlayOptions : PlayOptionValues
{
    // The same seed gives the same notes.
    std::uint64_t randomSeed{};
};

// The options a player chose for the plays to come. Without a seed each play draws its own (OptionsForPlay).
struct ChosenPlayOptions : PlayOptionValues
{
    std::optional<std::uint64_t> randomSeed;
};

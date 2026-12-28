#pragma once
#include <algorithm>
#include <array>
#include <optional>
#include <string_view>

// The HP gauges (HP-01). The numbers are a record's `HpGauge` and judged gauge, so they never change. Legacy is the
// gauge the records before these were played with: it is read from a record and cannot be chosen or counted.
enum class HpGaugeKind : unsigned char
{
    Legacy,
    Floating,
    Easy,
    Normal,
    Hard,
    Lunatic
};

// How one gauge counts. Amounts are percent points for a whole note's share (HpNoteShares).
struct HpGaugeRule
{
    double start{};
    // For a gauge with a clear line the amounts are those of the whole chart, so each note has them divided by the
    // note count and the same share of misses passes charts of any length. For one that ends when empty they are a
    // note's own.
    double recovery{}, decrease{};
    // HP at or above this at the end of the play clears; none for a gauge that only has to last.
    std::optional<double> clearPercent;
    // The gauge is over once it is empty and does not recover.
    bool endsWhenEmpty{};
};

struct HpGaugeDescription
{
    HpGaugeKind kind{};
    std::string_view name; // The key of its name in the text table, after "HpGauge.".
    // None for Floating, which counts the others, and for Legacy.
    std::optional<HpGaugeRule> rule;
};

// In HpGaugeKind order.
inline constexpr std::array HpGaugeDescriptions{
    HpGaugeDescription{HpGaugeKind::Legacy, "legacy", std::nullopt},
    HpGaugeDescription{HpGaugeKind::Floating, "floating", std::nullopt},
    HpGaugeDescription{HpGaugeKind::Easy, "easy", HpGaugeRule{30.0, 180.0, 1695.0, 60.0, false}},
    HpGaugeDescription{HpGaugeKind::Normal, "normal", HpGaugeRule{30.0, 180.0, 2820.0, 60.0, false}},
    HpGaugeDescription{HpGaugeKind::Hard, "hard", HpGaugeRule{100.0, 0.225, 9.0, std::nullopt, true}},
    HpGaugeDescription{HpGaugeKind::Lunatic, "lunatic", HpGaugeRule{100.0, 0.18, 18.0, std::nullopt, true}},
};

// The gauges a player chooses from in Play options, in the order shown; the first is the default.
inline constexpr std::array HpGauges{HpGaugeKind::Floating, HpGaugeKind::Easy, HpGaugeKind::Normal, HpGaugeKind::Hard,
                                     HpGaugeKind::Lunatic};
// The gauges Floating counts together, the highest first (HP-01): the result is the first that passed.
inline constexpr std::array FloatingHpGauges{HpGaugeKind::Lunatic, HpGaugeKind::Hard, HpGaugeKind::Normal,
                                             HpGaugeKind::Easy};
// The clear line of the records played before these gauges.
inline constexpr double LegacyHpClearPercent = 60.0;

[[nodiscard]] constexpr const HpGaugeDescription *FindHpGauge(const HpGaugeKind kind) noexcept
{
    const auto found = std::ranges::find(HpGaugeDescriptions, kind, &HpGaugeDescription::kind);
    return found == HpGaugeDescriptions.end() ? nullptr : &*found;
}

// The rule of a gauge that counts; none for Legacy, Floating and an unknown kind.
[[nodiscard]] constexpr std::optional<HpGaugeRule> HpRuleOf(const HpGaugeKind kind) noexcept
{
    const HpGaugeDescription *const gauge = FindHpGauge(kind);
    return gauge == nullptr ? std::nullopt : gauge->rule;
}

// Where a gauge of this kind starts; the Legacy gauge started empty.
[[nodiscard]] constexpr double HpStartPercentOf(const HpGaugeKind kind) noexcept
{
    const std::optional<HpGaugeRule> rule = HpRuleOf(kind);
    return rule ? rule->start : 0.0;
}

// The line a gauge of this kind has to reach, for the play's gauge and the result's graph; none when it has no line.
[[nodiscard]] constexpr std::optional<double> HpClearPercentOf(const HpGaugeKind kind) noexcept
{
    if (kind == HpGaugeKind::Legacy)
        return LegacyHpClearPercent;
    const std::optional<HpGaugeRule> rule = HpRuleOf(kind);
    return rule ? rule->clearPercent : std::nullopt;
}

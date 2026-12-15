#pragma once
#include "Common/LevelHundredths.h"
#include <compare>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

// HP drain multiplier; independent of judgement windows, with exact hundredths.
class HpLevel final
{
  public:
    static constexpr double Minimum = level_hundredths::Minimum, Maximum = level_hundredths::Maximum, Default = 9.0;
    // Why a value is not a level, for a chart, a typed field or a stored value that is refused.
    static constexpr std::string_view Requirement = "HP must be 1.00..100.00 in steps of 0.01.";

    constexpr HpLevel() noexcept = default;
    // A level written in code, or from OsuTaikoConverter until it moves to From; data goes through From.
    HpLevel(const double value)
    {
        if (!IsValid(value))
            throw std::invalid_argument(std::string(Requirement));
        hundredths_ = level_hundredths::Of(value);
    }
    // The level of a value from data (a chart, a record, a typed field), or nothing when it is not one.
    [[nodiscard]] static std::optional<HpLevel> From(const double value) noexcept
    {
        if (!IsValid(value))
            return std::nullopt;
        HpLevel level;
        level.hundredths_ = level_hundredths::Of(value);
        return level;
    }
    [[nodiscard]] static bool IsValid(const double value) noexcept
    {
        return level_hundredths::IsLevel(value);
    }
    [[nodiscard]] double Value() const noexcept
    {
        return hundredths_ / level_hundredths::Scale;
    }
    [[nodiscard]] std::string Format() const
    {
        return level_hundredths::Format(hundredths_);
    }
    auto operator<=>(const HpLevel &) const = default;

  private:
    std::uint16_t hundredths_{level_hundredths::Constant(Default)};
};

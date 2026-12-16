#pragma once

#include <compare>
#include <cstdint>
#include <optional>

class RationalNumber final
{
public:
    using Representation = std::int64_t;

    RationalNumber() = default;
    explicit RationalNumber(Representation numerator) noexcept;
    RationalNumber(
        Representation numerator,
        Representation denominator);

    [[nodiscard]] Representation Numerator() const noexcept;
    [[nodiscard]] Representation Denominator() const noexcept;
    [[nodiscard]] long double Value() const noexcept;

    [[nodiscard]] RationalNumber operator+() const noexcept;
    [[nodiscard]] RationalNumber operator-() const;
    [[nodiscard]] RationalNumber operator+(
        const RationalNumber& right) const;
    [[nodiscard]] RationalNumber operator-(
        const RationalNumber& right) const;
    [[nodiscard]] RationalNumber operator*(Representation scalar) const;
    // The same arithmetic as values: nothing where a 64-bit numerator or denominator would overflow. A chart a user
    // wrote or an osu! map may hold such fractions. The operators above are for operands already checked this way
    // (positions the chart holds, small grid steps); an overflow there is a bug (FailContract), and so is a
    // denominator below one in the constructor.
    [[nodiscard]] std::optional<RationalNumber> TryAdd(const RationalNumber& right) const noexcept;
    [[nodiscard]] std::optional<RationalNumber> TrySubtract(const RationalNumber& right) const noexcept;
    [[nodiscard]] std::optional<RationalNumber> TryMultiply(Representation scalar) const noexcept;

    RationalNumber& operator+=(const RationalNumber& right);
    RationalNumber& operator-=(const RationalNumber& right);
    RationalNumber& operator*=(Representation scalar);

    [[nodiscard]] std::strong_ordering operator<=> (
        const RationalNumber& right) const noexcept;
    [[nodiscard]] bool operator==(
        const RationalNumber& right) const noexcept = default;

private:
    Representation numerator_{};
    Representation denominator_{1};
};

// Keep the existing chart-facing spelling while the implementation uses
// the corrected RationalNumber value type.
using Rational = RationalNumber;

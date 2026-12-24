#pragma once
#include "PhantomCore.h"
#include <algorithm>
#include <cmath>
#include <limits>

// A place on screen as its owner counts it (monitor pixels, play screen units).
struct PositionValue
{
    double x{}, y{};
    [[nodiscard]] friend bool operator==(const PositionValue &, const PositionValue &) = default;
};

// Dragging a picture to a new position, the same in every panel that moves one (the options' screen position, the
// editor's BG preview): the picture follows the pointer from where it was pressed, in whole steps of its value. An axis
// the pointer did not move keeps its value, a fraction included. Whoever owns the drag shows Value while the button is
// held, applies it once at the release and drops the drag to cancel it.
class PositionDrag final
{
  public:
    // The values the picture may take; without one it goes wherever the pointer does.
    struct Range
    {
        static constexpr double Unbounded = std::numeric_limits<double>::infinity();
        PositionValue least{-Unbounded, -Unbounded}, most{Unbounded, Unbounded};
    };

    PositionDrag(const PhantomCore::Point pressed, const PositionValue from) noexcept
        : pressed_(pressed), from_(from), value_(from)
    {
    }
    // unit: how far the pointer goes, in its own coordinates, for one step of the value on each axis; negative on an
    // axis where the two run opposite ways.
    void Follow(const PhantomCore::Point pointer, const PhantomCore::Point unit, const Range &range = {}) noexcept
    {
        value_ = {Moved(from_.x, (pointer.x - pressed_.x) / unit.x, range.least.x, range.most.x),
                  Moved(from_.y, (pointer.y - pressed_.y) / unit.y, range.least.y, range.most.y)};
    }
    [[nodiscard]] const PositionValue &From() const noexcept { return from_; }
    [[nodiscard]] const PositionValue &Value() const noexcept { return value_; }

  private:
    [[nodiscard]] static double Moved(const double from, const float distance, const double least,
                                      const double most) noexcept
    {
        const double steps = std::round(distance);
        // Adding 0 turns a rounded -0 into 0.
        const double moved = steps == 0 ? from : std::round(from + steps) + 0.0;
        return std::clamp(moved, least, most);
    }

    PhantomCore::Point pressed_;
    PositionValue from_, value_;
};

#pragma once

// How well a caption reads on its plate, for tests of the theme's colours.

#include "PhantomCore.h"

#include <algorithm>
#include <cmath>

// What a colour with its own alpha comes to over an opaque one.
[[nodiscard]] inline PhantomCore::Color ColorOver(const PhantomCore::Color top, const PhantomCore::Color under) noexcept
{
    const auto mix = [&top](const float a, const float b) { return a * top.alpha + b * (1 - top.alpha); };
    return {mix(top.red, under.red), mix(top.green, under.green), mix(top.blue, under.blue), 1};
}

// The WCAG contrast of two opaque colours: 1 for the same colour, 21 for black and white.
[[nodiscard]] inline float ColorContrast(const PhantomCore::Color first, const PhantomCore::Color second)
{
    const auto luminance = [](const PhantomCore::Color c) {
        const auto linear = [](const float v) {
            return v <= .04045F ? v / 12.92F : std::pow((v + .055F) / 1.055F, 2.4F);
        };
        return .2126F * linear(c.red) + .7152F * linear(c.green) + .0722F * linear(c.blue);
    };
    const float a = luminance(first), b = luminance(second);
    return (std::max(a, b) + .05F) / (std::min(a, b) + .05F);
}

#include "ChartBackgroundCrossfade.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

using namespace PhantomCore;

namespace
{
    // alpha moved toward target by at most step.
    [[nodiscard]] float Toward(const float alpha, const float target, const float step) noexcept
    {
        return alpha < target ? std::min(alpha + step, target) : std::max(alpha - step, target);
    }

    [[nodiscard]] bool Draws(const ChartBackgroundCrossfade::Layer &layer, const std::filesystem::path &path) noexcept
    {
        return layer.picture && layer.picture->path == path;
    }
}

void ChartBackgroundCrossfade::Show(ChartBackgroundPicture picture)
{
    if (Draws(current_, picture.path))
    {
        current_.picture = std::move(picture);
        next_.reset();
        showCurrent_ = true;
        return;
    }
    if (Draws(previous_, picture.path) && previous_.alpha >= 1)
    {
        // Back to the BG under the one fading in at x: it goes on top at 1 - x over the other at 1, which draws the
        // same A(1 - x) + Bx, and fades in from there.
        Layer over{std::move(picture), 1 - current_.alpha};
        previous_ = std::move(current_);
        previous_.alpha = 1;
        current_ = std::move(over);
        next_.reset();
        showCurrent_ = true;
        return;
    }
    next_ = std::move(picture);
    StartNext();
}

void ChartBackgroundCrossfade::Hide() noexcept
{
    showCurrent_ = false;
    next_.reset();
}

void ChartBackgroundCrossfade::SetOffset(const std::filesystem::path &path, const Point offset) noexcept
{
    for (auto *const held : {&current_.picture, &previous_.picture, &next_})
        if (*held && (*held)->path == path)
            (*held)->offset = offset;
}

bool ChartBackgroundCrossfade::Advance(const double seconds, const bool covers)
{
    const double elapsed = std::isfinite(seconds) ? std::max(seconds, 0.0) : 0.0;
    const auto step = static_cast<float>(std::min(elapsed / FadeSeconds, 1.0));
    const std::array before{backdrop_, previous_.alpha, current_.alpha};
    const float target = showCurrent_ && current_.picture ? 1.0F : 0.0F;
    // Under a BG that is fully in and covers the board nothing shows: what changes there is done at once.
    if (current_.alpha >= 1 && covers)
    {
        previous_.alpha = 0;
        backdrop_ = target;
    }
    // Bottom to top: the backdrop, previous_, current_.
    const bool currentRising = current_.alpha < target, currentFalling = current_.alpha > target;
    const bool previousFalling = previous_.alpha > 0;
    const bool backdropFalling = backdrop_ > target;
    const bool aboveSettled = !currentRising && !currentFalling && !previousFalling;
    if (backdropFalling || aboveSettled)
        backdrop_ = Toward(backdrop_, target, step);
    if (!currentRising && !backdropFalling)
        previous_.alpha = Toward(previous_.alpha, 0, step);
    const bool underGone = !backdropFalling && !previousFalling;
    if (currentRising || underGone)
        current_.alpha = Toward(current_.alpha, target, step);
    const bool faded = before != std::array{backdrop_, previous_.alpha, current_.alpha};
    const bool dropped = DropFadedOut();
    const bool started = StartNext();
    return faded || dropped || started;
}

bool ChartBackgroundCrossfade::Holds(const std::filesystem::path &path) const noexcept
{
    const bool shown = showCurrent_ && Draws(current_, path);
    return shown || (next_ && next_->path == path);
}

void ChartBackgroundCrossfade::Clear() noexcept
{
    current_ = {};
    previous_ = {};
    next_.reset();
    backdrop_ = 0;
    showCurrent_ = false;
}

bool ChartBackgroundCrossfade::StartNext()
{
    if (!next_)
        return false;
    // A layer at 0 shows nothing, so it can take a picture at once.
    if (current_.alpha <= 0)
    {
        current_.picture = std::move(next_);
    }
    else if (previous_.alpha <= 0)
    {
        // The shown BG goes under at the alpha it had; the new one fades in over it.
        previous_ = std::move(current_);
        current_ = {std::move(next_), 0.0F};
    }
    else
    {
        return false;
    }
    next_.reset();
    showCurrent_ = true;
    return true;
}

bool ChartBackgroundCrossfade::DropFadedOut() noexcept
{
    bool dropped = false;
    if (previous_.picture && previous_.alpha <= 0)
    {
        previous_.picture.reset();
        dropped = true;
    }
    const bool currentGone = !showCurrent_ && current_.alpha <= 0;
    if (current_.picture && currentGone)
    {
        current_.picture.reset();
        dropped = true;
    }
    return dropped;
}

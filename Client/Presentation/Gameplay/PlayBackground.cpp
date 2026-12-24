#include "PlayBackground.h"
#include "Presentation/BackgroundLayout.h"
#include <utility>

using namespace PhantomCore;

void PlayBackground::Initialize(const Size window)
{
    SetWindow(window);
    if (path_)
        read_.Start(*path_);
}

void PlayBackground::SetWindow(const Size window)
{
    read_.SetScreen(ScreenImageFit(window));
}

bool PlayBackground::Update()
{
    auto outcome = read_.Update();
    if (outcome.failure)
    {
        // A larger read that fails keeps the image shown; only a BG never shown warns.
        if (!shown_)
            warning_ = std::move(*outcome.failure);
        settled_ = true;
        return false;
    }
    if (!outcome.image)
        return false;
    settled_ = true;
    return Show(std::move(outcome.image));
}

bool PlayBackground::Show(ImageLease image)
{
    if (shown_ && image.Get().value == shown_->image.Get().value)
        return false;
    const auto size = DrawableImageSize(*visuals_, image.Get());
    if (!size)
    {
        if (!shown_)
            warning_ = "Background image has no size.";
        return false;
    }
    // The new lease is taken before the old one ends; the Scene puts the new image on both screens in this same
    // Update, before a frame draws again.
    shown_ = Shown{std::move(image), *size};
    warning_.reset();
    return true;
}

void PlayBackground::Reset() noexcept
{
    read_.Clear();
    shown_.reset();
    warning_.reset();
    settled_ = false;
}

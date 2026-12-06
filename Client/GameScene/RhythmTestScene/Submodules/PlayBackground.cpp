#include "PlayBackground.h"
#include "Presentation/BackgroundLayout.h"
#include <span>
#include <utility>
#include <variant>

using namespace PhantomCore;

void PlayBackground::Initialize(Visual2DRenderSystem &rendering, const Size window)
{
    read_.Initialize(rendering);
    SetWindow(window);
    read_.Start(path_);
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
        if (!image_)
            warning_ = std::move(*outcome.failure);
        settled_ = true;
        return false;
    }
    if (!outcome.ready)
        return false;
    settled_ = true;
    return Show();
}

bool PlayBackground::Show()
{
    try
    {
        // A registration that adds an entry made this handle; one that adds none found it registered (borrowed).
        const std::size_t entries = visuals_.ImageCount();
        auto registered = visuals_.TryRegisterImage(read_.Request().path, read_.Request().fit);
        const bool made = visuals_.ImageCount() > entries;
        if (auto *const failure = std::get_if<std::string>(&registered))
        {
            if (!image_)
                warning_ = std::move(*failure);
            return false;
        }
        const ImageHandle image = std::get<ImageHandle>(registered);
        if (image.value == image_.value)
            return false;
        const auto size = DrawableImageSize(visuals_, image);
        if (!size)
        {
            if (made)
                visuals_.ReleaseImage(image);
            if (!image_)
                warning_ = "Background image has no size.";
            return false;
        }
        // The new handle is registered before the old one leaves; the renderer keeps a released slot for the
        // frames that may still draw it, and the Scene puts the new image on screen in this same Update.
        ReleaseOwned();
        image_ = image;
        ownsImage_ = made;
        imageSize_ = *size;
        warning_.reset();
        return true;
    }
    catch (const std::exception &error) // style-allow(catch): the upload throws on device errors; the optional BG only warns.
    {
        if (!image_)
            warning_ = error.what();
        return false;
    }
}

void PlayBackground::ReleasePrepared(Visual2DRenderSystem &rendering) const
{
    if (!path_.empty())
        rendering.ReleasePreparedFiles(std::span{&path_, 1});
}

void PlayBackground::ReleaseOwned() noexcept
{
    if (std::exchange(ownsImage_, false))
        visuals_.ReleaseImage(image_);
}

void PlayBackground::Reset() noexcept
{
    read_.Clear();
    ReleaseOwned();
    image_ = {};
    imageSize_ = {};
    warning_.reset();
    settled_ = false;
}

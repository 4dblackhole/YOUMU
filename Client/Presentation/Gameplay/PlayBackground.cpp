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
    if (!outcome.ready)
        return false;
    settled_ = true;
    return Show();
}

bool PlayBackground::Show()
{
    try
    {
        const ImageRequest &request = read_.Request().value(); // Update reported it ready.
        auto leased = visuals_->TryLeaseImage(request.path, request.fit);
        if (auto *const failure = std::get_if<std::string>(&leased))
        {
            if (!shown_)
                warning_ = std::move(*failure);
            return false;
        }
        ImageLease &image = std::get<ImageLease>(leased);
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
    catch (const std::exception &error) // style-allow(catch): the upload throws on device errors; the optional BG only warns.
    {
        if (!shown_)
            warning_ = error.what();
        return false;
    }
}

void PlayBackground::ReleasePrepared(Visual2DRenderSystem &rendering) const
{
    if (path_)
        rendering.ReleasePreparedFiles(std::span{&*path_, 1});
}

void PlayBackground::Reset() noexcept
{
    read_.Clear();
    shown_.reset();
    warning_.reset();
    settled_ = false;
}

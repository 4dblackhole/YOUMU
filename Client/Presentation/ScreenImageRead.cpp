#include "ScreenImageRead.h"
#include "BackgroundLayout.h"
#include <utility>
#include <variant>

using namespace PhantomCore;

void ScreenImageRead::Start(const std::filesystem::path &path)
{
    DropPending();
    request_ = ImageRequest{path, screen_};
    pending_ = true;
}

ScreenImageReadOutcome ScreenImageRead::Update()
{
    // A picture shown or still decoding for a smaller screen is read again; the shown one stays until then.
    if (request_ && ImageFitGrew(request_->fit, screen_))
    {
        DropPending();
        request_->fit = screen_;
        pending_ = true;
    }
    if (!pending_ || !request_)
        return {};
    if (!reading_)
    {
        // A file that cannot be opened fails here; one that opens is leased at once and read on the worker.
        auto leased = visuals_->TryLeaseImage(request_->path, request_->fit);
        if (auto *const reason = std::get_if<std::string>(&leased))
        {
            pending_ = false;
            return {{}, std::move(*reason)};
        }
        reading_ = std::get<ImageLease>(std::move(leased));
    }
    auto status = visuals_->GetImageStatus(reading_.Get());
    if (auto *const reason = std::get_if<std::string>(&status))
    {
        DropPending();
        return {{}, std::move(*reason)};
    }
    if (std::get<ImagePreparation>(status) == ImagePreparation::Pending)
        return {};
    pending_ = false;
    return {std::move(reading_), std::nullopt};
}

void ScreenImageRead::DropPending() noexcept
{
    pending_ = false;
    reading_.Reset();
}

void ScreenImageRead::Clear() noexcept
{
    DropPending();
    request_.reset();
}

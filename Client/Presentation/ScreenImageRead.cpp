#include "ScreenImageRead.h"
#include "BackgroundLayout.h"
#include <span>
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
    if (rendering_ != nullptr)
    {
        auto status = rendering_->PrepareImages(std::span{&*request_, 1});
        if (auto *const reason = std::get_if<std::string>(&status))
        {
            pending_ = false;
            return {false, std::move(*reason)};
        }
        if (std::get<ImagePreparation>(status) == ImagePreparation::Pending)
            return {};
    }
    pending_ = false;
    return {true, std::nullopt};
}

void ScreenImageRead::DropPending() noexcept
{
    if (!std::exchange(pending_, false) || rendering_ == nullptr || !request_)
        return;
    try
    {
        rendering_->ReleasePreparedImages(std::span{&*request_, 1});
    }
    catch (const std::exception &) // style-allow(catch): the list of a noexcept drop may fail to allocate; nothing is lost.
    {
        // The decoded picture stays prepared; it is used if the same picture is read again.
    }
}

void ScreenImageRead::Clear() noexcept
{
    DropPending();
    request_.reset();
}

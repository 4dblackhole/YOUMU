#pragma once

#include "PhantomCore.h"
#include "Screenshots/ScreenshotNotice.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// How one requested screenshot ended.
struct ScreenshotEnd
{
    ScreenshotNotice notice{};
    // The file it was (or would have been) saved as; empty when it was not taken (Busy).
    std::filesystem::path path;
    // The HRESULT of a failed write; 0 otherwise.
    std::int32_t errorCode{};
};

// F12 screenshots: the next drawn frame is saved as a PNG in the screenshot folder by the engine's writer thread
// (RenderContext::SaveImageFile), so the game loop neither copies nor encodes it. A frame that was not drawn
// (a resize, a lost device) is asked for once more. The game client (YOUMUGame) owns one as a value member.
class ScreenshotCapture final
{
  public:
    explicit ScreenshotCapture(std::filesystem::path folder) : folder_(std::move(folder)) {}

    [[nodiscard]] const std::filesystem::path &Folder() const noexcept { return folder_; }
    // Saves the next drawn frame. Requests before that frame is drawn are one screenshot.
    void Request() noexcept { requested_ = true; }
    // Whether the next drawn frame is saved; the game hides its corner toasts in it.
    [[nodiscard]] bool CapturesNextFrame() const noexcept { return requested_; }
    // From the game's render hook, after every screen is drawn: asks the engine for the file when one is requested.
    void Render(const PhantomCore::RenderContext &context);
    // Screenshots that ended since the last call, in the order they were taken; each is logged.
    [[nodiscard]] std::vector<ScreenshotEnd> TakeEnded();
    // Screenshots asked of the engine that have not ended.
    [[nodiscard]] std::size_t PendingCount() const noexcept { return pending_.size(); }

  private:
    struct Pending
    {
        // Shared with the engine's writer thread, which finishes it.
        std::shared_ptr<const PhantomCore::ImageFileSave> save;
        std::filesystem::path path;
        // Already the second request for a frame that was not drawn.
        bool retry{};
    };
    // The end of a finished save, or nothing when it is asked again.
    [[nodiscard]] std::optional<ScreenshotEnd> End(const Pending &pending);

    const std::filesystem::path folder_;
    std::vector<Pending> pending_;
    bool requested_{};
    bool retryNext_{};
};

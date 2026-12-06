#include "Screenshots/ScreenshotCapture.h"
#include "Diagnostics/GameLog.h"
#include "Screenshots/ScreenshotNaming.h"

#include <format>
#include <utility>

using namespace PhantomCore;

void ScreenshotCapture::Render(const RenderContext &context)
{
    if (!std::exchange(requested_, false))
        return;
    std::vector<std::filesystem::path> taken;
    taken.reserve(pending_.size());
    for (const auto &pending : pending_)
        taken.push_back(pending.path);
    auto path = NextScreenshotPath(folder_, LocalScreenshotTime(), taken);
    auto save = context.SaveImageFile(path);
    pending_.push_back({std::move(save), std::move(path), std::exchange(retryNext_, false)});
}

std::optional<ScreenshotEnd> ScreenshotCapture::End(const Pending &pending)
{
    const ImageFileResult &result = pending.save->Result();
    const std::string file = game_log::ToUtf8(pending.path.filename().wstring());
    if (result.outcome == ImageFileOutcome::Saved)
    {
        game_log::Write("screenshot: saved " + file);
        return ScreenshotEnd{ScreenshotNotice::Saved, pending.path, 0};
    }
    if (result.outcome == ImageFileOutcome::Busy)
    {
        game_log::Write("screenshot: skipped, earlier screenshots are still being written");
        return ScreenshotEnd{ScreenshotNotice::Busy, {}, 0};
    }
    if (result.outcome == ImageFileOutcome::Cancelled)
    {
        if (!pending.retry)
        {
            // The frame was not drawn; the next one is.
            requested_ = true;
            retryNext_ = true;
            return std::nullopt;
        }
        game_log::Write("screenshot: two frames in a row were not drawn; " + file + " was not saved");
        return ScreenshotEnd{ScreenshotNotice::Unreadable, pending.path, 0};
    }
    game_log::Write(std::format("screenshot: {} was not saved: {} failed (0x{:08X})", file, result.step,
                                static_cast<std::uint32_t>(result.errorCode)));
    return ScreenshotEnd{NoticeOfWriteError(result.errorCode), pending.path, result.errorCode};
}

std::vector<ScreenshotEnd> ScreenshotCapture::TakeEnded()
{
    std::vector<ScreenshotEnd> ended;
    std::erase_if(pending_,
                  [&](const Pending &pending)
                  {
                      if (!pending.save->Finished())
                          return false;
                      if (auto end = End(pending))
                          ended.push_back(std::move(*end));
                      return true;
                  });
    return ended;
}

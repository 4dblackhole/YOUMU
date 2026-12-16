#include "Screenshots/ScreenshotCapture.h"
#include "GameLog/GameLog.h"
#include "Screenshots/ScreenshotNaming.h"
#include "Utf8/Utf8.h"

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

namespace
{
    [[nodiscard]] ScreenshotSaveOutcome SaveOutcome(const ImageFileOutcome outcome) noexcept
    {
        if (outcome == ImageFileOutcome::Saved)
            return ScreenshotSaveOutcome::Saved;
        if (outcome == ImageFileOutcome::Cancelled)
            return ScreenshotSaveOutcome::Cancelled;
        return outcome == ImageFileOutcome::Busy ? ScreenshotSaveOutcome::Busy : ScreenshotSaveOutcome::Failed;
    }
} // namespace

std::optional<ScreenshotEnd> ScreenshotCapture::End(const Pending &pending)
{
    const ImageFileResult &result = pending.save->Result();
    ScreenshotStep step = StepAfterSave(SaveOutcome(result.outcome), pending.retry, pending.path, result.errorCode);
    if (step.askAgain)
    {
        // The frame was not drawn; the next one is (and hides the toasts again).
        requested_ = true;
        retryNext_ = true;
    }
    if (!step.end)
        return std::nullopt;
    // A skipped one (Busy) is not logged: holding F12 down a while would fill the log, and the toast says it.
    const std::string file = utf8::PathToUtf8Lossy(pending.path.filename());
    if (step.end->notice == ScreenshotNotice::Saved)
        game_log::Write("screenshot: saved " + file);
    else if (step.end->notice == ScreenshotNotice::Unreadable)
        game_log::Write("screenshot: two frames in a row were not drawn; " + file + " was not saved");
    else if (step.end->notice != ScreenshotNotice::Busy)
        game_log::Write(std::format("screenshot: {} was not saved: {} failed (0x{:08X})", file, result.step,
                                    static_cast<std::uint32_t>(result.errorCode)));
    return std::move(step.end);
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

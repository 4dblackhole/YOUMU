#include "Screenshots/ScreenshotNotice.h"

#include <array>
#include <cstddef>

namespace
{
    // HRESULT_FROM_WIN32 of ERROR_DISK_FULL, ERROR_HANDLE_DISK_FULL and ERROR_ACCESS_DENIED.
    constexpr std::int32_t DiskFull = static_cast<std::int32_t>(0x80070070);
    constexpr std::int32_t HandleDiskFull = static_cast<std::int32_t>(0x80070027);
    // STG_E_MEDIUMFULL: the WIC file stream reports a full disk this way.
    constexpr std::int32_t MediumFull = static_cast<std::int32_t>(0x80030070);
    constexpr std::int32_t AccessDenied = static_cast<std::int32_t>(0x80070005);

    // One row per ScreenshotNotice, in its order.
    constexpr std::array<ScreenshotNoticeText, 6> Texts{{
        {ToastTone::Success, "Screenshot.savedTitle", "Screenshot.savedMessage"},
        {ToastTone::Warning, "Screenshot.skippedTitle", "Screenshot.busyMessage"},
        {ToastTone::Error, "Screenshot.failedTitle", "Screenshot.diskFullMessage"},
        {ToastTone::Error, "Screenshot.failedTitle", "Screenshot.accessDeniedMessage"},
        {ToastTone::Error, "Screenshot.failedTitle", "Screenshot.unreadableMessage"},
        {ToastTone::Error, "Screenshot.failedTitle", "Screenshot.failedMessage"},
    }};
    static_assert(Texts.size() == static_cast<std::size_t>(ScreenshotNotice::Failed) + 1);
} // namespace

ScreenshotNotice NoticeOfWriteError(const std::int32_t errorCode) noexcept
{
    const bool full = errorCode == DiskFull || errorCode == HandleDiskFull;
    if (full || errorCode == MediumFull)
        return ScreenshotNotice::DiskFull;
    return errorCode == AccessDenied ? ScreenshotNotice::AccessDenied : ScreenshotNotice::Failed;
}

ScreenshotStep StepAfterSave(const ScreenshotSaveOutcome outcome, const bool retry, const std::filesystem::path &path,
                             const std::int32_t errorCode)
{
    if (outcome == ScreenshotSaveOutcome::Saved)
        return {ScreenshotEnd{ScreenshotNotice::Saved, path, std::nullopt}, false};
    if (outcome == ScreenshotSaveOutcome::Busy)
        return {ScreenshotEnd{ScreenshotNotice::Busy, std::nullopt, std::nullopt}, false};
    if (outcome == ScreenshotSaveOutcome::Failed)
    {
        // A failed write without a code (0) names the file, as a code does not tell more than "failed".
        const auto code = errorCode != 0 ? std::optional(errorCode) : std::nullopt;
        return {ScreenshotEnd{NoticeOfWriteError(errorCode), path, code}, false};
    }
    // Cancelled: the next drawn frame once, then the player is told.
    if (!retry)
        return {std::nullopt, true};
    return {ScreenshotEnd{ScreenshotNotice::Unreadable, path, std::nullopt}, false};
}

ScreenshotNoticeText TextOf(const ScreenshotNotice notice) noexcept
{
    return Texts[static_cast<std::size_t>(notice)];
}

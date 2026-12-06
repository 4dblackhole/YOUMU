#include "Screenshots/ScreenshotNotice.h"

#include <array>
#include <cstddef>

namespace
{
    // HRESULT_FROM_WIN32 of ERROR_DISK_FULL, ERROR_HANDLE_DISK_FULL and ERROR_ACCESS_DENIED.
    constexpr std::int32_t DiskFull = static_cast<std::int32_t>(0x80070070);
    constexpr std::int32_t HandleDiskFull = static_cast<std::int32_t>(0x80070027);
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
    if (errorCode == DiskFull || errorCode == HandleDiskFull)
        return ScreenshotNotice::DiskFull;
    return errorCode == AccessDenied ? ScreenshotNotice::AccessDenied : ScreenshotNotice::Failed;
}

ScreenshotNoticeText TextOf(const ScreenshotNotice notice) noexcept
{
    return Texts[static_cast<std::size_t>(notice)];
}

#pragma once

#include "Presentation/ToastMotion.h"

#include <cstdint>
#include <string_view>

// How one F12 screenshot ended, as the player is told in a corner toast.
enum class ScreenshotNotice : std::uint8_t
{
    Saved,
    // Earlier screenshots were still being written (the engine's limit); this one was not taken.
    Busy,
    DiskFull,
    AccessDenied,
    // The frame was not drawn twice in a row (a resize or a lost device), so there was nothing to save.
    Unreadable,
    Failed,
};

// A failed write by its HRESULT: disk full, access denied, or any other failure.
[[nodiscard]] ScreenshotNotice NoticeOfWriteError(std::int32_t errorCode) noexcept;

// The toast's tone and text keys. The title is an English caption; the message is explanatory copy in the selected
// language, formatted with one detail (the file name when saved, the error code when a write failed).
struct ScreenshotNoticeText
{
    ToastTone tone{};
    std::string_view titleKey;
    std::string_view messageKey;
};
[[nodiscard]] ScreenshotNoticeText TextOf(ScreenshotNotice notice) noexcept;

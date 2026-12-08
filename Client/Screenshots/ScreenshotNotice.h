#pragma once

#include "Presentation/ToastMotion.h"

#include <cstdint>
#include <filesystem>
#include <optional>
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

// How the engine ended one save (its ImageFileOutcome, which this logic library does not include).
enum class ScreenshotSaveOutcome : std::uint8_t
{
    Saved,
    Failed,
    // The frame was not drawn (a resize, a lost device).
    Cancelled,
    // Too many saves were being written; nothing was read.
    Busy,
};

// How one requested screenshot ended.
struct ScreenshotEnd
{
    ScreenshotNotice notice{};
    // The file it was (or would have been) saved as; none when it was not taken (Busy).
    std::optional<std::filesystem::path> path;
    // The HRESULT of a failed write; none otherwise.
    std::optional<std::int32_t> errorCode;
};

// What a finished save leads to: its end for the toast, or none when the next drawn frame is asked for instead
// (a frame that was not drawn gets one more try; the second miss is Unreadable).
struct ScreenshotStep
{
    std::optional<ScreenshotEnd> end;
    bool askAgain{};
};
// retry: the save was already the second try. path: the file asked for; errorCode: the HRESULT of a failed write.
[[nodiscard]] ScreenshotStep StepAfterSave(ScreenshotSaveOutcome outcome, bool retry, const std::filesystem::path &path,
                                           std::int32_t errorCode);

// The toast's tone and text keys. The title is an English caption; the message is explanatory copy in the selected
// language, formatted with one detail (the file name when saved, the error code when a write failed).
struct ScreenshotNoticeText
{
    ToastTone tone{};
    std::string_view titleKey;
    std::string_view messageKey;
};
[[nodiscard]] ScreenshotNoticeText TextOf(ScreenshotNotice notice) noexcept;

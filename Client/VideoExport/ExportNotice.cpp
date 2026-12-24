#include "VideoExport/ExportNotice.h"

#include "GameFlow/GameplayReplay.h"
#include "GameLog/GameLog.h"
#include "Screenshots/ScreenshotNotice.h"
#include "Texts/Utf8Text.h"
#include "Utf8/Utf8.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>

namespace
{
    // MF_E_TOPO_CODEC_NOT_FOUND, REGDB_E_CLASSNOTREG and MF_E_PLATFORM_NOT_INITIALIZED: Windows has no such encoder, as
    // in an N edition without the Media Feature Pack.
    constexpr std::array MissingEncoder{static_cast<std::int32_t>(0xC00D5212), static_cast<std::int32_t>(0x80040154),
                                        static_cast<std::int32_t>(0xC00D36B0)};
    // MF_E_INVALIDMEDIATYPE: the encoder does not take a picture of this size.
    constexpr auto RefusedPicture = static_cast<std::int32_t>(0xC00D36B4);

    [[nodiscard]] std::wstring Reason(const PhantomCore::VideoFileResult &result, const TextCatalog &texts)
    {
        // The files fail the way a screenshot's does.
        const ScreenshotNotice written = NoticeOfWriteError(result.errorCode);
        if (written == ScreenshotNotice::DiskFull)
            return std::wstring(texts.Get("VideoExport.diskFullMessage"));
        if (written == ScreenshotNotice::AccessDenied)
            return std::wstring(texts.Get("VideoExport.accessDeniedMessage"));
        if (std::ranges::find(MissingEncoder, result.errorCode) != MissingEncoder.end())
            return std::wstring(texts.Get("VideoExport.noEncoderMessage"));
        if (result.errorCode == RefusedPicture)
            return std::wstring(texts.Get("VideoExport.sizeMessage"));
        const std::wstring code = std::format(L"0x{:08X}", static_cast<std::uint32_t>(result.errorCode));
        return texts.Format("VideoExport.failedMessage", code);
    }
    [[nodiscard]] std::wstring Reason(const ReplayProblem problem, const TextCatalog &texts)
    {
        return std::wstring(ReplayProblemText(texts, problem));
    }
    [[nodiscard]] std::wstring Reason(const std::string &cause, const TextCatalog &)
    {
        return utf8_text::ToDisplay(cause);
    }

    [[nodiscard]] ToastContent Toast(const ReplayExportSaved &saved, const TextCatalog &texts,
                                     const std::filesystem::path &folder)
    {
        game_log::Write("video saved: " + utf8::PathToUtf8Lossy(saved.path.filename()));
        const std::wstring name = saved.path.filename().wstring();
        return {ToastTone::Success, std::wstring(texts.Get("VideoExport.savedTitle")),
                texts.Format("VideoExport.savedMessage", name), folder};
    }
    [[nodiscard]] ToastContent Toast(const ReplayExportFailed &failed, const TextCatalog &texts,
                                     const std::filesystem::path &folder)
    {
        if (const auto *const file = std::get_if<PhantomCore::VideoFileResult>(&failed.cause))
            game_log::Write(std::format("video not saved: {} (0x{:08X})", file->step,
                                        static_cast<std::uint32_t>(file->errorCode)));
        return {ToastTone::Error, std::wstring(texts.Get("VideoExport.failedTitle")),
                std::visit([&](const auto &cause) { return Reason(cause, texts); }, failed.cause), folder};
    }
} // namespace

ToastContent ExportToast(const ReplayExportEnd &end, const TextCatalog &texts, const std::filesystem::path &folder)
{
    return std::visit([&](const auto &kind) { return Toast(kind, texts, folder); }, end);
}

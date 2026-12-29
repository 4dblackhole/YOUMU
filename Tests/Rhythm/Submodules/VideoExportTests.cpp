#include "VideoExport/ExportPlan.h"
#include "VideoExport/VideoNaming.h"
#include "TestSupport.h"

#include <chrono>
#include <cmath>
#include <optional>
#include <string>

namespace tests
{
    void TestVideoNames()
    {
        constexpr ScreenshotTime Noon{2026, 12, 22, 12, 3, 9};
        Require(VideoFileName(L"Clockwork Aviary", L"Oni", Noon, 1) == L"Clockwork Aviary - Oni 2026-12-22_12-03-09.mp4",
                "A video is named after its song, chart and time.");
        Require(VideoFileName(L"a/b:c?", L"\x3042*", Noon, 2) == L"a_b_c_ - \x3042_ 2026-12-22_12-03-09_2.mp4",
                "Characters a file name cannot have are replaced, other languages stay.");
        const std::wstring cut = VideoFileName(std::wstring(300, L'x'), std::wstring(79, L'y') + L"\xD83D\xDE00", Noon, 1);
        Require(cut.size() < 200, "Long titles leave room for the time.");
        Require(cut.find(L'\xD83D') == std::wstring::npos, "A cut never leaves half a character.");

        const TemporaryDirectory folder("youmu-video-names");
        const auto first = NextVideoPath(folder.Path(), L"Song", L"Oni", Noon);
        Require(first == folder.Path() / VideoFileName(L"Song", L"Oni", Noon, 1), "An empty folder takes the plain name.");
        WriteTextFile(first, "mp4");
        Require(NextVideoPath(folder.Path(), L"Song", L"Oni", Noon) == folder.Path() / VideoFileName(L"Song", L"Oni", Noon, 2),
                "A file on disk is never replaced.");
    }

    void TestExportPlan()
    {
        using std::chrono::microseconds;
        Require(!ExportPlan::ShowsPlay(47) && ExportPlan::ShowsPlay(48), "The result alone lasts 0.8 s.");
        Require(!ExportPlan::Mix(47) && !ExportPlan::Mix(54), "Only the 0.1 s between them mixes.");
        float before = 0.0F;
        for (std::uint64_t frame = 48; frame < 54; ++frame)
        {
            const auto share = ExportPlan::Mix(frame);
            Require(share && *share > before && *share < 1.0F, "The play covers the result more in every mixed frame.");
            before = *share;
        }
        Require(std::abs(*ExportPlan::Mix(48) - (1.0F - *ExportPlan::Mix(53))) < 1e-6F, "The mix is even.");

        // Ten seconds of chart at twice the speed are five of video, after the result's 0.8 s.
        const ExportPlan plan(microseconds{10'000'000}, 2.0);
        Require(plan.Progress(0) == 0.0, "Nothing is written at first.");
        Require(std::abs(plan.Progress(174) - 0.5) < 0.01, "Half of the frames are half of the progress.");
        Require(plan.Progress(100'000) == 1.0, "The progress never passes its end.");
        // A failure's 1.8 s after the play are 108 frames more, whatever the play's speed.
        const ExportPlan failed(microseconds{10'000'000}, 2.0, 1.8);
        Require(std::abs(failed.Progress(174 + 54) - 0.5) < 0.01, "What follows the play counts in the video's own time.");

        Require(VideoBitsPerSecond(1920, 1080) == 16'000'000, "Full HD takes 16 Mbps.");
        Require(VideoBitsPerSecond(3840, 2160) == 64'000'000, "Four times the pixels take four times the bits.");
        Require(VideoBitsPerSecond(320, 180) == 4'000'000, "A small picture keeps enough bits for its text.");
    }
} // namespace tests

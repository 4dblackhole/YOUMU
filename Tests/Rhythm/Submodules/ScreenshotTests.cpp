#include "Presentation/NoticeFade.h"
#include "Presentation/ToastMotion.h"
#include "Screenshots/ScreenshotNaming.h"
#include "Screenshots/ScreenshotNotice.h"
#include "TestSupport.h"

#include <cmath>
#include <limits>
#include <set>
#include <vector>

namespace tests
{
    namespace
    {
        constexpr ScreenshotTime Noon{2026, 12, 7, 12, 3, 9};

        [[nodiscard]] bool Near(const double a, const double b) noexcept
        {
            return std::abs(a - b) < 1e-4;
        }
    } // namespace

    void TestScreenshotNames()
    {
        Require(ScreenshotFileName(Noon, 1) == L"YOUMU_2026-12-07_12-03-09.png",
                "The plain name is the product and the zero-padded local time.");
        Require(ScreenshotFileName(Noon, 2) == L"YOUMU_2026-12-07_12-03-09_2.png" &&
                    ScreenshotFileName(Noon, 12) == L"YOUMU_2026-12-07_12-03-09_12.png",
                "A second screenshot in the same second gets _2, and so on.");
        Require(ScreenshotFileName({2027, 1, 1, 0, 0, 0}, 1) == L"YOUMU_2027-01-01_00-00-00.png",
                "Midnight keeps every field two digits.");

        const TemporaryDirectory folder("youmu-screenshot-names");
        const auto first = NextScreenshotPath(folder.Path(), Noon, {});
        Require(first == folder.Path() / ScreenshotFileName(Noon, 1), "An empty folder takes the plain name.");
        // A save still being written holds its name; a file on disk holds its name too; a gap is reused.
        const std::vector<std::filesystem::path> pending{first};
        const auto second = NextScreenshotPath(folder.Path(), Noon, pending);
        Require(second == folder.Path() / ScreenshotFileName(Noon, 2), "A pending save's name is not given again.");
        WriteTextFile(second, "png");
        WriteTextFile(folder.Path() / ScreenshotFileName(Noon, 3), "png");
        const auto fourth = NextScreenshotPath(folder.Path(), Noon, pending);
        Require(fourth == folder.Path() / ScreenshotFileName(Noon, 4), "Files on disk are never replaced.");
        Require(NextScreenshotPath(folder.Path() / L"missing", Noon, {}) ==
                    folder.Path() / L"missing" / ScreenshotFileName(Noon, 1),
                "A folder that does not exist yet takes the plain name (the save makes it).");

        // Short stress: 300 screenshots in one second all get different names.
        std::vector<std::filesystem::path> taken;
        std::set<std::filesystem::path> unique;
        for (int index = 0; index < 300; ++index)
        {
            taken.push_back(NextScreenshotPath(folder.Path(), Noon, taken));
            unique.insert(taken.back());
        }
        Require(unique.size() == taken.size(), "Screenshots in one second never share a name.");
        Require(taken.back() == folder.Path() / ScreenshotFileName(Noon, 302),
                "The names skip the two files on disk and continue in order.");
    }

    // The saved band's and the local offset notice's time: whole, then an even fade, then over.
    void TestNoticeFade()
    {
        NoticeFade fade{2.0, 0.4};
        Require(fade.Opacity() == 1.0F && !fade.Over(), "A notice starts whole.");
        fade.Advance(2.0);
        Require(fade.Opacity() == 1.0F && !fade.Over(), "The notice is whole to the end of its hold.");
        fade.Advance(0.1);
        Require(Near(fade.Opacity(), 0.75) && !fade.Over(), "A quarter of the fade takes a quarter of the opacity.");
        fade.Advance(0.2);
        Require(Near(fade.Opacity(), 0.25) && !fade.Over(), "The fade is even.");
        fade.Restart();
        Require(fade.Opacity() == 1.0F && !fade.Over(), "A restart shows the notice whole again.");
        fade.Advance(-5.0);
        fade.Advance(std::numeric_limits<double>::quiet_NaN());
        fade.Advance(std::numeric_limits<double>::infinity());
        Require(fade.Opacity() == 1.0F && !fade.Over(), "Time that is not a step forward changes nothing.");
        fade.Advance(100.0);
        Require(fade.Opacity() == 0.0F && fade.Over(), "One long step ends the notice.");
    }

    void TestScreenshotNotices()
    {
        Require(NoticeOfWriteError(static_cast<std::int32_t>(0x80070070)) == ScreenshotNotice::DiskFull &&
                    NoticeOfWriteError(static_cast<std::int32_t>(0x80070027)) == ScreenshotNotice::DiskFull,
                "Both Win32 disk-full codes read as a full disk.");
        Require(NoticeOfWriteError(static_cast<std::int32_t>(0x80030070)) == ScreenshotNotice::DiskFull,
                "The stream's medium-full code reads as a full disk.");
        Require(NoticeOfWriteError(static_cast<std::int32_t>(0x80070005)) == ScreenshotNotice::AccessDenied,
                "Access denied reads as no permission.");
        Require(NoticeOfWriteError(static_cast<std::int32_t>(0x800700B7)) == ScreenshotNotice::Failed &&
                    NoticeOfWriteError(static_cast<std::int32_t>(0x80004005)) == ScreenshotNotice::Failed,
                "Other codes are a plain failure that shows the code.");
        Require(TextOf(ScreenshotNotice::Saved).tone == ToastTone::Success &&
                    TextOf(ScreenshotNotice::Saved).messageKey == "Screenshot.savedMessage",
                "A saved screenshot is a success toast that names the file.");
        Require(TextOf(ScreenshotNotice::Busy).tone == ToastTone::Warning, "A skipped screenshot is a warning.");
        for (const auto notice : {ScreenshotNotice::DiskFull, ScreenshotNotice::AccessDenied,
                                  ScreenshotNotice::Unreadable, ScreenshotNotice::Failed})
            Require(TextOf(notice).tone == ToastTone::Error && TextOf(notice).titleKey == "Screenshot.failedTitle",
                    "Every failure is an error toast with the same title.");
    }

    void TestScreenshotSteps()
    {
        const std::filesystem::path file = L"Data/Screenshots/YOUMU_2026-12-07_12-03-09.png";
        const auto saved = StepAfterSave(ScreenshotSaveOutcome::Saved, false, file, 0);
        Require(!saved.askAgain && saved.end.has_value(), "A saved screenshot ends at once.");
        Require(saved.end->notice == ScreenshotNotice::Saved && saved.end->path == file,
                "A saved screenshot ends with its file.");
        const auto busy = StepAfterSave(ScreenshotSaveOutcome::Busy, false, file, 0);
        Require(!busy.askAgain && busy.end.has_value(), "A skipped screenshot ends at once.");
        Require(busy.end->notice == ScreenshotNotice::Busy && !busy.end->path,
                "A skipped screenshot ends without a file (none was asked for).");
        const auto full = StepAfterSave(ScreenshotSaveOutcome::Failed, false, file, static_cast<std::int32_t>(0x80070070));
        Require(full.end && full.end->notice == ScreenshotNotice::DiskFull && full.end->path == file,
                "A failed write ends with its reason and the file it was for.");
        Require(full.end->errorCode == static_cast<std::int32_t>(0x80070070), "The failure keeps its code.");
        const auto uncoded = StepAfterSave(ScreenshotSaveOutcome::Failed, false, file, 0);
        Require(uncoded.end && !uncoded.end->errorCode && uncoded.end->path == file,
                "A failed write without a code names its file, not 0x00000000.");
        // A frame that was not drawn: asked again once, then the player is told.
        const auto first = StepAfterSave(ScreenshotSaveOutcome::Cancelled, false, file, 0);
        Require(first.askAgain && !first.end, "The first missed frame asks for the next one and shows nothing yet.");
        const auto second = StepAfterSave(ScreenshotSaveOutcome::Cancelled, true, file, 0);
        Require(!second.askAgain && second.end && second.end->notice == ScreenshotNotice::Unreadable,
                "The second miss in a row ends as unreadable.");
        const auto retried = StepAfterSave(ScreenshotSaveOutcome::Saved, true, file, 0);
        Require(retried.end && retried.end->notice == ScreenshotNotice::Saved, "A retry that is drawn is saved.");
    }

    void TestToastMotion()
    {
        ToastTimeline toast;
        Require(toast.Opacity() == 0 && toast.SlideOut() == 1 && !toast.Exiting(), "A new toast is out of sight.");
        toast.Advance(ToastTiming::Enter / 2, false);
        Require(toast.Opacity() > .5F && toast.Opacity() < 1, "Halfway in, the fade-in is past half.");
        Require(toast.SlideOut() > 0 && toast.SlideOut() < .5F, "Halfway in, the slide has covered most of the way.");
        toast.Advance(ToastTiming::Enter / 2, false);
        Require(toast.Opacity() == 1 && toast.SlideOut() == 0, "An entered toast is in place and opaque.");
        // The hold pauses under the pointer, then runs out.
        toast.Advance(ToastTiming::Hold * 10, true);
        Require(!toast.Exiting() && toast.Opacity() == 1, "A hovered toast does not count down.");
        toast.Advance(ToastTiming::Hold - .01, false);
        Require(!toast.Exiting(), "The hold lasts its whole time.");
        toast.Advance(.01 + ToastTiming::Exit / 2, false);
        Require(toast.Exiting() && Near(toast.Opacity(), .5) && toast.SlideOut() == 0,
                "The exit fades in place; the time past the hold carries into it.");
        toast.Advance(ToastTiming::Exit / 2, false);
        Require(toast.Finished() && toast.Opacity() == 0, "The toast finishes when the exit ends.");

        // Dismissed while entering: it fades from where it was and never comes back.
        ToastTimeline early;
        early.Advance(ToastTiming::Enter / 2, false);
        const float before = early.Opacity();
        early.Dismiss();
        early.Advance(ToastTiming::Exit / 2, false);
        Require(Near(early.Opacity(), before / 2), "A dismissed entering toast fades from its own opacity.");
        early.Dismiss();
        early.Advance(ToastTiming::Exit / 2, false);
        Require(early.Finished(), "A second dismissal does not restart the exit.");
        ToastTimeline once;
        once.Advance(ToastTiming::Enter + ToastTiming::Hold + ToastTiming::Exit, false);
        Require(once.Finished(), "One long step runs a toast through its whole life.");
        once.Advance(-1, true);
        Require(once.Finished(), "A negative step changes nothing.");

        Require(EaseOutCubic(0) == 0 && EaseOutCubic(1) == 1 && EaseOutCubic(2) == 1, "The ease-out stays within 0..1.");
        Require(EaseOutCubic(.5F) > .5F, "The ease-out starts fast.");
        float position = 0;
        position = ApproachEaseOut(position, 72, ToastTiming::Shift);
        Require(position > 72 * .94F && position < 72, "A move covers about 95% of the gap in the shift time.");
        position = ApproachEaseOut(position, 72, 1.0);
        Require(position == 72, "It settles on the target.");
        Require(ApproachEaseOut(10, 0, 0) == 10, "No time, no move.");
    }
} // namespace tests

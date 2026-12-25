#include "App/ExitSave.h"

#include "App/OptionSettings.h"
#include "Records/RecordWriter.h"

using namespace PhantomCore;

std::optional<std::string> TakeDraggedWindowPosition(OptionSettings &settings, IWindowControl *const window)
{
    if (window == nullptr)
        return std::nullopt;
    const std::optional<WindowPosition> position = window->TakeUserMove();
    if (!position)
        return std::nullopt;
    auto candidate = settings.Values();
    candidate.windowPosition = position;
    return settings.Save(candidate);
}

std::vector<std::string> SaveOptionsAtExit(OptionSettings &settings, IWindowControl *const window)
{
    std::vector<std::string> problems;
    if (const auto error = TakeDraggedWindowPosition(settings, window))
        problems.push_back("The window position was not saved: " + *error);
    if (const auto error = settings.WriteFile())
        problems.push_back("Option.ini was not saved: " + *error);
    return problems;
}

std::vector<std::string> SaveAtSessionEnd(OptionSettings &settings, IWindowControl *const window, RecordWriter &records,
                                          const std::chrono::milliseconds recordWait)
{
    // The options first: they are quick, and the wait below may use up the time Windows gives.
    std::vector<std::string> problems = SaveOptionsAtExit(settings, window);
    if (!records.WaitForQueued(recordWait))
        problems.emplace_back("Play records were still being saved when the wait for them ended.");
    return problems;
}

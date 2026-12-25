#pragma once

#include "PhantomCore.h"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

class OptionSettings;
class RecordWriter;

// What the game puts on disk as its run ends. A normal exit saves the options here and leaves the queued records to
// RecordWriter's destructor. When Windows ends the session there may be no exit after it, so both are saved at once.

// How long a session end waits for the queued records. Windows gives the whole answer about five seconds, and the
// options are written before this wait.
inline constexpr std::chrono::milliseconds SessionEndRecordWait{3000};

// A framed window the user dragged starts in the same place next time: a finished drag the window still holds goes
// into the option values (memory only). Why it was refused, or nothing; no window and no drag are nothing too.
[[nodiscard]] std::optional<std::string> TakeDraggedWindowPosition(OptionSettings &settings,
                                                                   PhantomCore::IWindowControl *window);

// Every option change of this run reaches Option.ini, once (OptionSettings::WriteFile), with a window drag the last
// frames did not take yet. The lines for the log about what was not saved; none when all of it is in the file.
[[nodiscard]] std::vector<std::string> SaveOptionsAtExit(OptionSettings &settings,
                                                         PhantomCore::IWindowControl *window);

// Windows is ending the session: the options as at an exit, then the records still queued, for at most recordWait.
// It only saves, so it may run in the middle of an Update, and again later: what is already on disk is not written
// twice, and an option changed afterwards is written by the next call or by the exit. The lines for the log about
// what was not saved.
[[nodiscard]] std::vector<std::string> SaveAtSessionEnd(OptionSettings &settings, PhantomCore::IWindowControl *window,
                                                        RecordWriter &records,
                                                        std::chrono::milliseconds recordWait = SessionEndRecordWait);

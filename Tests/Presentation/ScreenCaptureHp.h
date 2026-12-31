#pragma once
#include "PhantomCore.h"

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

// What a capture run left: the picture, or why there is none.
struct CaptureOutcome
{
    bool saved{};
    std::string failure;
};

// The HP screens of the capture tool (ScreenCapture.cpp), each drawn with the game's own views and colours:
//   hp-gauge          the play screen's gauge (GameplayHpView) for each gauge, and as Floating changes it
//   hp-floating       plays with Floating that came down to Normal, before and after the last note, as they counted it
//   hp-result         the result screen of a Floating play that Hard decided
//   hp-result-easy    the result screen of a Floating play that Easy decided
//   hp-result-failed  the result screen of a play its Hard gauge ended
//   hp-lamps          the colour of a record's band for each state (the colours of SongRecordView, not its list)
// Null for another name.
[[nodiscard]] std::unique_ptr<PhantomCore::IGameClient> MakeHpCapture(std::string_view screen, std::filesystem::path out,
                                                                    CaptureOutcome &outcome);

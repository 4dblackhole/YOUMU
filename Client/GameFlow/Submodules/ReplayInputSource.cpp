#include "GameFlow/Submodules/ReplayInputSource.h"

void ReplayInputSource::Judge(const PlayStretch &stretch, PlaySession &session, IPlayStepReceiver &receiver)
{
    keys_.pressed.Clear();
    while (auto played = playback_.Next(session, stretch.until))
    {
        if (played->pressedKey)
            keys_.pressed.Insert(*played->pressedKey);
        played->result.audioCues.clear(); // Scheduled beforehand (KnownCues).
        receiver.Receive(std::move(played->result), played->pressedKey.has_value());
    }
    keys_.held = playback_.HeldKeys();
}

bool ReplayInputSource::MoveTo(PlaySession &session, const RhythmTime time)
{
    playback_.MoveTo(session, time);
    keys_ = {playback_.HeldKeys(), {}};
    return true;
}

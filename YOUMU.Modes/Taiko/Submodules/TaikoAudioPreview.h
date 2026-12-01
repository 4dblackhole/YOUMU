#pragma once
#include "Timing/MusicalTimeline.h"
#include <optional>
#include <string>

struct TaikoPreviewCue
{
    RhythmTime time;
    SoundId sound;
};
struct TaikoAudioPreview
{
    std::vector<TaikoPreviewCue> cues;
    // The first long-note option the play build would report as a diagnostic; the preview then has no cues.
    std::optional<std::string> error;
};
// Ideal head/tick sounds only; free input and balloon completion times
// depend on the player and cannot be predicted from chart data.
[[nodiscard]] TaikoAudioPreview BuildTaikoAudioPreview(const PatternDocument &, const EffectDocument &,
                                                       const MusicalTimeline &,
                                                       const std::vector<CompiledPatternNote> &);

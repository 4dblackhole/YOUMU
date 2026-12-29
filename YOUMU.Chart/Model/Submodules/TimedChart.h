#pragma once
#include "Automation/TimedEffects.h"
#include "Judgement/JudgeLevel.h"
#include "Timing/ChartTiming.h"
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

// A chart that is ready to play: only the notes that play, each with its finished times, and no musical positions.
// Every kind of chart file is read into this, and a mode builds its play session from it alone.

// What a long note is besides its head; its mode reads only what its type uses.
struct TimedLongNote
{
    RhythmTime end{};
    // The ticks to hit, in time order.
    std::vector<RhythmTime> tickTimes;
    // The hits asked for.
    std::size_t hitCount{};
};

struct TimedNote
{
    RhythmTime time{};
    // The mode's note type.
    int keyType{};
    // The side of a note whose type does not name one (Taiko's Buzz).
    std::optional<NoteAction> side;
    // The note's own hit sound, an ID of TimedChart::hitSoundFiles; empty for the type's.
    SoundId hitSound;
    double scrollMultiplier{1};
    // Judged with the Syncopation range.
    bool syncopation{};
    std::optional<TimedLongNote> longNote;
};

// From `time` on, the notes and presses of one key type sound as `sound`, an ID of TimedChart::hitSoundFiles.
struct TimedSoundChange
{
    RhythmTime time{};
    int keyType{};
    SoundId sound;
};

struct TimedChart
{
    std::filesystem::path sourcePath;
    std::string name;
    JudgeLevel judgementLevel;
    ChartTiming timing;
    // The measures that show a line.
    std::vector<RhythmTime> measureLines;
    // Empty when the play has no metronome.
    std::vector<MetronomeBeat> metronomeBeats;
    TimedEffects effects;
    // In the order a play numbers them.
    std::vector<TimedNote> notes;
    std::map<SoundId, std::filesystem::path> hitSoundFiles;
    // In time order for each key type.
    std::vector<TimedSoundChange> soundChanges;
    // What reading the chart reports; a chart with an Error among them does not start.
    std::vector<Diagnostic> diagnostics;
};

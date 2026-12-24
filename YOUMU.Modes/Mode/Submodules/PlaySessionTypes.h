#pragma once

#include "Model/Submodules/CompiledChart.h"
#include "Mode/Submodules/NoteVisualKind.h"
#include "Scroll/ScrollGear.h"
#include "Timing/MusicalTimeline.h"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// How a note of several hits looks while it waits for one last hit with this action.
struct LastHitVisual
{
    NoteAction action{};
    NoteVisualKind visualKind{NoteVisualKind::Unknown};
};

struct NotePresentationInfo
{
    NoteVisualKind visualKind{NoteVisualKind::Unknown};
    // A long note's tail; nothing for a tap.
    std::optional<RhythmTime> endTime;
    std::vector<RhythmTime> tickTimes;
    double scrollMultiplier{1};
    // The mode's constant table for a note that changes its look at its last hit; empty for one that keeps it.
    std::span<const LastHitVisual> lastHitVisuals;

    // How `note`, the note this describes, looks in its state now.
    [[nodiscard]] NoteVisualKind VisualNow(const INote &note) const noexcept;
};

struct AutomationValue
{
    EffectCommandType type{EffectCommandType::Custom};
    std::string target;
    double value{};
};

struct MeasureLinePresentationInfo
{
    RhythmTime timing{};
    double scrollMultiplier{1};
};

struct TimedSoundOverride
{
    RhythmTime time{};
    InternedName sound;
};

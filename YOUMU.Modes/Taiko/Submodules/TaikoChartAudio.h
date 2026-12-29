#pragma once
#include "TaikoNoteDefinition.h"
#include "TaikoSoundIds.h"
#include "Timing/MusicalTimeline.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

inline std::string ChartSoundId(const std::string &index)
{
    return "Chart.HitSound." + index;
}
inline std::string InputSound(TaikoAction action)
{
    return action == TaikoAction::Don ? DonHit : KatHit;
}
// The sound of a note hit by `action`; `chartSound` is the note's own (ChartSoundId), empty for none.
inline std::string NoteSound(const SoundId &chartSound, TaikoAction action, bool big = false)
{
    if (!chartSound.empty())
        return chartSound;
    if (big)
        return action == TaikoAction::Don ? BigDonFirstHit : BigKatFirstHit;
    return InputSound(action);
}
struct TimedSoundBinding
{
    std::string_view sound;
    int keyType;
};
inline constexpr TimedSoundBinding TimedSoundBindings[]{
    {DonHit, 1},       {BigDonFirstHit, 1}, {DonFreeInput, 1},
    {LongNoteTick, 1}, {KatHit, 2},         {BigKatFirstHit, 2},
    {KatFreeInput, 2}};

// A hit sound change in force from its compiled time; soundIndex borrows the effects it was compiled from.
struct TimedHitSoundChange
{
    RhythmTime time{};
    std::string_view soundIndex;
};
// The timed changes of Don (key 1) and Kat (key 2), indexed by key − 1.
using TimedHitSoundChanges = std::array<std::vector<TimedHitSoundChange>, 2>;
// Each key's hit sound changes that take effect, compiled once, in time order (equal times in the document's order).
// Play and preview both build their overrides here. `takes` sees every change first: play reports and leaves out the
// ones it refuses; a change it takes still needs an active position and a Don or Kat key.
template <class Takes>
[[nodiscard]] TimedHitSoundChanges CompileHitSoundChanges(const EffectDocument &effects, const MusicalTimeline &timeline,
                                                          Takes &&takes)
{
    TimedHitSoundChanges changes;
    for (const auto &change : effects.hitSoundChanges)
    {
        if (!takes(change) || !timeline.IsPositionActive(change.position))
            continue;
        if (change.keyType == 1 || change.keyType == 2)
            changes[static_cast<std::size_t>(change.keyType - 1)].push_back(
                {timeline.Compile(change.position), change.soundIndex});
    }
    for (auto &key : changes)
        std::ranges::stable_sort(key, {}, &TimedHitSoundChange::time);
    return changes;
}

// Preview uses play's semantic IDs and compiled-time overrides (CompileHitSoundChanges). Namespaced
// explicit chart assignments take precedence over timed defaults.
inline std::string ResolveSound(std::string sound, RhythmTime time, const TimedHitSoundChanges &changes)
{
    int key = 0;
    for (const auto &binding : TimedSoundBindings)
        if (sound == binding.sound)
            key = binding.keyType;
    if (key == 0)
        return sound;
    const auto &timed = changes[static_cast<std::size_t>(key - 1)];
    const auto next = std::ranges::upper_bound(timed, time, {}, &TimedHitSoundChange::time);
    return next == timed.begin() ? sound : ChartSoundId(std::string(std::prev(next)->soundIndex));
}

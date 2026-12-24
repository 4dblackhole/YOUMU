#pragma once
#include "Note/Submodules/NoteTypes.h"
#include "Taiko/TaikoMode.h"
#include "TaikoChartAudio.h"
#include "TaikoNoteOptions.h"
#include "Automation/InterpolationExpression.h"
#include "Timing/MusicalTimeline.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <variant>

// Borrow the already compiled commands for this build. Equal-time entries
// retain CompileEffects' musical-position/authored ordering.
class EffectLookup final
{
  public:
    explicit EffectLookup(const std::vector<CompiledEffectCommand> &commands)
    {
        for (const auto &command : commands)
        {
            index_.insert_or_assign({command.command.Type(), command.timing}, &command);
        }
    }
    const CompiledEffectCommand *Find(EffectCommandType type, RhythmTime time) const
    {
        const auto next = index_.upper_bound({type, time});
        if (next == index_.begin())
            return nullptr;
        const auto previous = std::prev(next);
        return previous->first.first == type ? previous->second : nullptr;
    }
    // The value at `time`, or the Error at the command's YME line when its curve has no value there: load-time
    // validation samples only 129 points, so a curve may still fail at a note or a measure start.
    [[nodiscard]] std::variant<double, Diagnostic> Value(EffectCommandType type, RhythmTime time,
                                                         double fallback = 1) const
    {
        const auto *selected = Find(type, time);
        if (!selected)
            return fallback;
        if (selected->duration <= RhythmDuration::zero())
            return selected->command.endValue;
        const auto sample = TryEvaluateInterpolation(
            selected->command,
            static_cast<double>(static_cast<long double>(time.count()) - selected->timing.count()) /
                static_cast<double>(selected->duration.count()));
        if (const auto *fault = std::get_if<InterpolationFault>(&sample))
            return Diagnostic{DiagnosticSeverity::Error, selected->command.source,
                              std::string(InterpolationFaultMessage(*fault))};
        return std::get<double>(sample);
    }

  private:
    // Points into the vector given to the constructor, which must outlive the lookup and not be resized.
    // CreateSession hands that vector to the session (SetEffects) only after its last lookup.
    std::map<std::pair<EffectCommandType, RhythmTime>, const CompiledEffectCommand *> index_;
};
inline bool UsesSyncopation(const EffectLookup &effects, const MusicalTimeline &timeline,
                            MusicalPosition position)
{
    const auto *selected = effects.Find(EffectCommandType::SyncopationZone, timeline.Compile(position));
    if (!selected || selected->command.endValue < .5)
        return false;
    const auto *const zone = std::get_if<SyncopationZoneEffect>(&selected->command.kind);
    if (zone == nullptr)
        return false;
    // The note lies on a 1/(4d) grid when its reduced fraction's denominator divides 4d; testing that needs no
    // product, which a hand-written fraction could overflow.
    const auto denominator = static_cast<std::uint64_t>(position.fraction.Denominator());
    for (const auto division : zone->excludedDivisions)
        if (static_cast<std::uint64_t>(division) * 4 % denominator == 0)
            return false;
    return true;
}
[[nodiscard]] inline bool IsPositionWithinMeasure(MusicalPosition position, const MusicalTimeline &timeline)
{
    if (position.measure < 0 || position.measure >= MaximumMeasureCount)
        return false;
    return position.fraction >= Rational{} && position.fraction < timeline.MeasureLength(position.measure);
}
inline void ConfigureHitSounds(PlaySession &session, const PatternDocument &pattern,
                               const EffectDocument &effects, const MusicalTimeline &timeline,
                               std::vector<Diagnostic> &diagnostics)
{
    std::map<SoundId, std::filesystem::path> files;
    std::set<std::string> used;
    for (const auto &note : pattern.notes)
    {
        if (!note.hitSound.empty())
            used.insert(note.hitSound);
    }
    for (const auto &change : effects.hitSoundChanges)
    {
        if (timeline.IsPositionActive(change.position))
            used.insert(change.soundIndex);
    }
    for (const auto &[index, path] : effects.hitSounds)
    {
        if (used.contains(index))
            files.emplace(ChartSoundId(index), (effects.sourcePath.parent_path() / path).lexically_normal());
    }
    session.SetHitSoundFiles(std::move(files));

    const auto timed = CompileHitSoundChanges(effects, timeline, [&](const HitSoundChange &change) {
        const bool knownKey = change.keyType == 1 || change.keyType == 2;
        if (knownKey && effects.hitSounds.contains(change.soundIndex) && IsPositionWithinMeasure(change.position, timeline))
            return true;
        diagnostics.push_back({DiagnosticSeverity::Error, change.source,
                               "Hit sound change references an undefined table index, "
                               "invalid key ID, or a position outside its measure."});
        return false;
    });
    std::array<std::vector<TimedSoundOverride>, 2> overrides;
    for (std::size_t key = 0; key < timed.size(); ++key)
        for (const auto &change : timed[key])
            overrides[key].push_back({change.time, session.Names().Intern(ChartSoundId(std::string(change.soundIndex)))});
    for (const auto &binding : TimedSoundBindings)
    {
        session.SetSoundOverrides(SoundId(binding.sound), overrides[static_cast<std::size_t>(binding.keyType - 1)]);
    }
}

[[nodiscard]] inline NoteAction ActionValue(const TaikoAction action) noexcept
{
    return static_cast<NoteAction>(action);
}

// A cue whose names `names` (the session's table) owns.
[[nodiscard]] inline AudioCueRequest Cue(InternedNameTable &names, const std::string_view sound,
                                         const std::string_view bus = "HitSound")
{
    AudioCueRequest result;
    result.sound = names.Intern(sound);
    result.bus = names.Intern(bus);
    return result;
}

[[nodiscard]] inline NoteVisualKind LongNoteVisualId(TaikoNoteType type,
                                                     std::optional<TaikoAction> buzzAction = std::nullopt) noexcept
{
    return TaikoVisual(type, buzzAction.value_or(TaikoAction::Don));
}
// A big or purple note with one hit left looks like the small note of that hit (UI-02.31).
inline constexpr std::array TaikoLastHitVisuals{
    LastHitVisual{static_cast<NoteAction>(TaikoAction::Don), NoteVisualKind::Don},
    LastHitVisual{static_cast<NoteAction>(TaikoAction::Kat), NoteVisualKind::Kat},
};
[[nodiscard]] inline NoteVisualKind TapVisualId(TaikoNoteType type) noexcept
{
    return TaikoVisual(type);
}

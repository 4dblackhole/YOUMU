#include "TaikoAudioPreview.h"
#include "TaikoChartAudio.h"
#include "TaikoChartNotes.h"
#include "TaikoNoteKinds.h"
#include <algorithm>

namespace
{
    // Resolves each cue's sound as play would: the chart's own sound, then timed overrides.
    class PreviewCues final : public ITaikoPreviewCues
    {
      public:
        PreviewCues(const EffectDocument &effects, const MusicalTimeline &timeline,
                    std::vector<TaikoPreviewCue> &cues, std::optional<std::string> &error) noexcept
            : effects_(effects),
              changes_(CompileHitSoundChanges(effects, timeline, [](const HitSoundChange &) { return true; })),
              cues_(cues), error_(error)
        {
        }
        void Append(const PatternNote &source, const TaikoAction action, const RhythmTime time,
                    const bool big) override
        {
            const bool listed = effects_.hitSounds.contains(source.hitSound);
            const SoundId sound = listed ? ChartSoundId(source.hitSound) : source.hitSound;
            cues_.push_back({time, ResolveSound(NoteSound(sound, action, big), time, changes_)});
        }
        void Reject(std::string reason) override
        {
            if (!error_)
                error_ = std::move(reason);
        }

      private:
        // Borrowed from BuildTaikoAudioPreview's arguments and result for that call.
        const EffectDocument &effects_; // style-allow(reference-member): one call
        // The hit sound changes, compiled once for every cue; they borrow effects_.
        const TimedHitSoundChanges changes_;
        std::vector<TaikoPreviewCue> &cues_; // style-allow(reference-member): one call
        std::optional<std::string> &error_; // style-allow(reference-member): one call
    };
} // namespace
TaikoAudioPreview BuildTaikoAudioPreview(const PatternDocument &,
                                         const EffectDocument &effects,
                                         const MusicalTimeline &timeline,
                                         const std::vector<CompiledPatternNote> &notes)
{
    std::vector<TaikoPreviewCue> cues;
    std::optional<std::string> error;
    PreviewCues writer(effects, timeline, cues, error);
    // The notes and long notes play builds (TaikoSessionBuilder::CreateSession), without its diagnostics.
    const auto chart = ResolveTaikoNotes(notes, timeline);
    for (std::size_t index = 0; index < chart.notes.size(); ++index)
    {
        const auto &compiled = chart.notes[index];
        const auto &note = compiled.note;
        const auto &role = chart.roles[index];
        const auto action = static_cast<TaikoPatternAction>(note.actionType);
        if (action == TaikoPatternAction::LongNoteEnd && role.fate == LongNoteFate::Played)
        {
            const auto &head = chart.notes[*role.partner];
            TaikoNoteKindOf(note.keyType).AppendLongPreview(head, compiled, timeline, writer);
            if (error)
                return {{}, std::move(error)};
            continue;
        }
        if (action != TaikoPatternAction::Down || chart.places[index] == LongNotePlace::Inside)
            continue;
        TaikoNoteKindOf(note.keyType).AppendTapPreview(note, compiled.timing, writer);
    }
    std::ranges::stable_sort(cues, {}, &TaikoPreviewCue::time);
    return {std::move(cues), std::nullopt};
}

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
            : effects_(effects), timeline_(timeline), cues_(cues), error_(error)
        {
        }
        void Append(const PatternNote &source, const TaikoAction action, const RhythmTime time,
                    const bool big) override
        {
            PatternNote note = source;
            if (effects_.hitSounds.contains(note.hitSound))
                note.hitSound = ChartSoundId(note.hitSound);
            cues_.push_back({time, ResolveSound(NoteSound(note, action, big), time, effects_, timeline_)});
        }
        void Reject(std::string reason) override
        {
            if (!error_)
                error_ = std::move(reason);
        }

      private:
        // Borrowed from BuildTaikoAudioPreview's arguments and result for that call.
        const EffectDocument &effects_;
        const MusicalTimeline &timeline_;
        std::vector<TaikoPreviewCue> &cues_;
        std::optional<std::string> &error_;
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
    std::optional<CompiledPatternNote> head;
    for (const auto &compiled : PlayableInSourceOrder(notes))
    {
        const auto &note = compiled.note;
        const auto action = static_cast<TaikoPatternAction>(note.actionType);
        if (action == TaikoPatternAction::LongNoteStart)
        {
            if (!head)
                head = compiled;
            continue;
        }
        if (action == TaikoPatternAction::LongNoteEnd)
        {
            if (!head || head->note.keyType != note.keyType)
                continue;
            TaikoNoteKindOf(note.keyType).AppendLongPreview(*head, compiled, timeline, writer);
            if (error)
                return {{}, std::move(error)};
            head.reset();
            continue;
        }
        if (action != TaikoPatternAction::Down || head)
            continue;
        TaikoNoteKindOf(note.keyType).AppendTapPreview(note, compiled.timing, writer);
    }
    std::ranges::stable_sort(cues, {}, &TaikoPreviewCue::time);
    return {std::move(cues), std::nullopt};
}

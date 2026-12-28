#pragma once
#include "Automation/InterpolationExpression.h"
#include "Automation/ScrollAutomation.h"
#include "Gauge/HpLevel.h"
#include "Gauge/HpGaugeSet.h"
#include "Timing/MetronomeBeats.h"
#include "Mode/ModeInputLayout.h"
#include "Mode/Replay/AttemptLog.h"
#include "Mode/Results/IPlayResultCollector.h"
#include "Mode/Submodules/PlaySessionTypes.h"
#include <algorithm>
#include <deque>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

class PlaySession final
{
  public:
    // A play that ran to its end goes on this long after its last note, in real time whatever Accelerate is.
    static constexpr RhythmDuration CompletionDelay{3'000'000};
    // Resolves the per-chart units: the clock, audio, results and records read the Accelerate multiplier. Gives why
    // the options cannot play a chart of this base BPM (PlayOptions::UnrepresentableScroll); nothing changes then.
    [[nodiscard]] std::optional<std::string_view> SetPlayOptions(PlayOptions options, double baseBpm)
    {
        const auto scroll = options.ScrollMultiplier(baseBpm);
        if (!scroll)
            return PlayOptions::UnrepresentableScroll;
        scrollMultiplier_ = *scroll;
        options.accelerate = options.AccelerateMultiplier(baseBpm);
        options.accelerateUnit = PlayOptions::ScrollUnit::Multiplier;
        playOptions_ = std::move(options);
        return std::nullopt;
    }
    const PlayOptions &Options() const noexcept { return playOptions_; }
    void SetHpLevel(HpLevel level) noexcept { hpLevel_ = level; }
    // The table that owns the names of this session's cues (notes, free input, sound changes). The builder fills it;
    // the cues it hands out borrow from it and do not outlive the session.
    [[nodiscard]] InternedNameTable &Names() noexcept
    {
        return names_;
    }
    HpLevel HealthLevel() const noexcept { return hpLevel_; }
    std::size_t PlayableNoteCount() const noexcept;
    // Empty documents remain valid for editor preview, but cannot enter gameplay.
    bool CanEnterGameplay() const noexcept { return PlayableNoteCount() != 0; }
    // Lends the play's HP, which takes every judgement from now on; null lends none. The owner keeps it at least as
    // long as it is lent.
    void SetHp(HpGaugeSet *hp) noexcept { hp_ = hp; }
    // The HP of a recorded attempt whose gauge is not counted any more: TakeResult gives it back as it was.
    struct RecordedHpResult
    {
        std::vector<HpGaugeState> gauges;
        std::optional<std::vector<HpHistoryPoint>> history;
    };
    void KeepRecordedHp(RecordedHpResult hp) { recordedHp_ = std::move(hp); }
    // Keeps a judgement range for the notes this session's gear will hold; they borrow the returned reference.
    const AccuracyRange &AddAccuracyRange(AccuracyRange range);
    ScrollGear &Gear() noexcept;
    [[nodiscard]] const ScrollGear &Gear() const noexcept;
    void SetTimeline(MusicalTimeline timeline);
    std::vector<MetronomeBeat> metronomeBeats;
    [[nodiscard]] const MusicalTimeline &Timeline() const;
    // Set the layout after creating its lanes.
    void SetInputLayout(ModeInputLayout layout);
    const ModeInputLayout &InputLayout() const noexcept
    {
        return inputLayout_;
    }
    const auto &InputMapping() const noexcept
    {
        return inputMapping_;
    }
    // Throws std::invalid_argument for a key outside the Virtual-Key range (PhysicalKeySet).
    void SetInputMapping(std::map<PhysicalKey, NoteAction> mapping);
    void SetFreeInputCue(NoteAction action, AudioCueRequest cue);
    // Why the effects cannot be played (a scroll speed curve ScrollAutomation cannot compile); the session keeps its
    // previous effects then.
    [[nodiscard]] std::optional<EditError> SetEffects(std::vector<CompiledEffectCommand> effects);
    const std::vector<CompiledEffectCommand> &Effects() const noexcept { return effects_; }
    // The effects' indices for each automation target, each track in time order.
    [[nodiscard]] const auto &EffectTracks() const noexcept { return effectTracks_; }
    // Changes whenever the effects' playback starts over: new effects, a restart, a rewind (AutomationPlayback).
    [[nodiscard]] std::uint64_t AutomationRevision() const noexcept { return automationRevision_; }
    void SetHitSoundFiles(std::map<SoundId, std::filesystem::path> files);
    [[nodiscard]] const std::map<SoundId, std::filesystem::path> &HitSoundFiles()
        const noexcept;
    void SetSoundOverrides(SoundId source, std::vector<TimedSoundOverride> changes);
    void SetMeasureLines(std::vector<MeasureLinePresentationInfo> measureLines);
    [[nodiscard]] const std::vector<MeasureLinePresentationInfo> &MeasureLines() const noexcept;
    void SetNotePresentation(NoteId noteId, NotePresentationInfo presentation);
    [[nodiscard]] const NotePresentationInfo *FindNotePresentation(
        NoteId noteId) const noexcept;
    void SetNoteScrollMultiplier(NoteId noteId, double multiplier);
    std::uint64_t PresentationRevision() const noexcept
    {
        return presentationRevision_;
    }
    [[nodiscard]] double MinimumScrollMultiplier() const noexcept
    {
        return std::min(minimumScrollMultiplier_, minimumMeasureScrollMultiplier_) * scroll_.MinimumMultiplier() * scrollMultiplier_;
    }
    long double ScrollDistance(RhythmTime target, RhythmTime current) const
    { return scroll_.Distance(target, current) * scrollMultiplier_; }
    // #OverallSpeed scales every distance on screen by its value now. The smallest value it takes (at the points the
    // effect check samples; 1 without the effect) bounds how far ahead notes can come into view.
    [[nodiscard]] double MinimumOverallSpeed() const noexcept { return minimumOverallSpeed_; }
    // The Overall speed at `time`: 1 before its first change; at a point its curve has no value, the Area's From.
    // The playing view reads it through AutomationPlayback, which keeps the last good value instead.
    [[nodiscard]] double OverallSpeedAt(RhythmTime time) const;

    [[nodiscard]] NoteProcessResult ProcessInput(PhysicalKey physicalKey,
                                                         InputEdge edge,
                                                         RhythmTime time);
    [[nodiscard]] NoteProcessResult Update(
        RhythmTime time, std::span<const PhysicalKey> heldPhysicalKeys = {});
    // Update with the held keys as a set, as an attempt's clock step keeps them.
    [[nodiscard]] NoteProcessResult UpdateHolding(RhythmTime time, const PhysicalKeySet &heldKeys);
    // Judges a step of an earlier attempt on the same chart (JudgedSteps), with its sounds.
    [[nodiscard]] NoteProcessResult Repeat(const AttemptJudgedStep &judged);
    void Reset() noexcept;
    // The attempt's controls. Each call is one step of the log: the marker and what it does to the judgements together.
    // A shown pause menu turns HP off for the attempt; an invisible one (Debug) does not.
    void RecordPause(RhythmTime time, bool menuShown);
    void RecordResume(RhythmTime from, RhythmTime to);
    void RecordSkip(RhythmTime from, RhythmTime to);
    // Turns HP off, then undoes the judgements at or after `to`, and those of keys pressed in a count-in `to` lies in.
    void Rewind(RhythmTime from, RhythmTime to);
    // Ends every unfinished note as a MISS.
    void RetireRemaining(RhythmTime time);
    // Undoes the judgements at or after target without a control: the Debug seek backwards, which judges active HP
    // again and drops the replay (DropReplay).
    void RewindJudgements(RhythmTime target);
    // The chart version (ChartVersionOf) of the files this session was made from; the result and its record keep it.
    // None for a session made from a document.
    void SetChartVersion(std::optional<std::string> version) { chartVersion_ = std::move(version); }
    [[nodiscard]] const std::optional<std::string> &ChartVersion() const noexcept { return chartVersion_; }
    // The result of this attempt keeps no replay (a Debug seek moved the clock without a control); Reset allows it again.
    void DropReplay() noexcept { keepsReplay_ = false; }
    bool CanUseHp() const noexcept
    {
        return !hpDisabled_ && PlayableNoteCount() != 0;
    }
    [[nodiscard]] bool HpDisabled() const noexcept
    {
        return hpDisabled_;
    }
    // The chosen gauge ended (HpGaugeSet::RanOut) while HP counted: every note left was settled as a MISS at that
    // step, and the play is over. Steps after it are not taken, so it is the last of the attempt's log.
    [[nodiscard]] bool HpRanOut() const noexcept
    {
        return hpRanOutAt_.has_value();
    }
    // The time of the step it ran out at.
    [[nodiscard]] std::optional<RhythmTime> HpRanOutAt() const noexcept
    {
        return hpRanOutAt_;
    }
    // What PlayResultSummary::IsFailed will say of this attempt once it is completed: HP counts and the gauge that
    // decides the result has not passed now. False without lent gauges (a playback, whose record says it).
    [[nodiscard]] bool HpFailed() const;
    void SetResultCollector(std::unique_ptr<IPlayResultCollector> collector);
    void SetResultInitialTime(RhythmTime time) noexcept;
    // The steps the judgements come from now, in the order they ran. TakeResult lets go of them.
    [[nodiscard]] std::vector<AttemptJudgedStep> JudgedSteps() const;
    // localOffsetChange: how far the local offset moved after this session was compiled (AttemptReplay).
    std::unique_ptr<IPlayResult> TakeResult(PlayEndReason reason, RhythmTime time,
                                            RhythmDuration localOffsetChange = {});
    [[nodiscard]] std::optional<double> AccuracyRate() const noexcept;
    [[nodiscard]] std::optional<AccuracyScore> Accuracy() const noexcept;
    [[nodiscard]] std::uint32_t Score() const noexcept;
    [[nodiscard]] PlayStatistics Statistics() const noexcept;
    [[nodiscard]] std::size_t FinalizedNoteCount() const noexcept;
    [[nodiscard]] const std::optional<NoteAccuracy> &LastNoteAccuracy() const noexcept;

  private:
    // First, so it is destroyed after every member whose cues borrow its names.
    InternedNameTable names_;
    // A step of attempt_ that the current judgements come from.
    struct JudgementStep
    {
        std::size_t index{};
        // Whether the input's action was held after it. The steps a Rewind removes may have pressed another key of
        // the action, so judging the input again cannot work it out.
        bool actionHeldAfter{};
    };
    // Judges a key edge; actionHeldAfter is worked out from the held keys unless the caller knows it.
    NoteProcessResult JudgeInput(const AttemptInput &input, std::optional<bool> actionHeldAfter);
    // Passes one step of judgementHistory_ to the notes again.
    class HistoryStep;
    void ResetNoteState(bool resetHp = true) noexcept;
    void ApplyPhysicalInput(PhysicalKey key, InputEdge edge);
    void ResolveHeldActions(std::span<const PhysicalKey> keys);
    void ResolveHeldActions(const PhysicalKeySet &keys);
    // Judges the notes up to time with the keys resolved already; heldBefore is what was held before that.
    NoteProcessResult UpdateNotes(RhythmTime time, const PhysicalKeySet &heldBefore);
    [[nodiscard]] PhysicalKeySet HeldKeySet() const;
    void RefreshHeldActions();
    NoteProcessResult RouteLaneInput(const RhythmInputEvent &input);
    AttemptLog attempt_;
    // The input and clock steps that still count, in the order they ran: Rewind takes out the ones it undoes.
    std::vector<JudgementStep> judgementHistory_;
    std::optional<std::string> chartVersion_;
    bool keepsReplay_{true};
    bool hpDisabled_{};
    std::optional<RhythmTime> hpRanOutAt_;
    // time: the step's, at which the notes left are settled when HP runs out with this result.
    void AccumulateAccuracy(const NoteProcessResult &result, RhythmTime time, bool keyPressed = false);
    // Settles every unfinished note as a MISS.
    void RetireNotes(RhythmTime time);
    void ResolveSoundOverrides(NoteProcessResult &result) const;

    PlayOptions playOptions_;
    HpLevel hpLevel_;
    // style-allow(raw-pointer-member): domain library: no engine dependency
    HpGaugeSet *hp_{}; // Borrowed from the play's owner (SetHp).
    std::optional<RecordedHpResult> recordedHp_;
    double scrollMultiplier_{1.0};
    ModeInputLayout inputLayout_;
    std::map<NoteAction, std::size_t> actionLanes_;
    // Declared before gear_ so the ranges outlive the notes that borrow them; a deque keeps their addresses.
    std::deque<AccuracyRange> accuracyRanges_;
    ScrollGear gear_;
    std::optional<MusicalTimeline> timeline_;
    std::map<PhysicalKey, NoteAction> inputMapping_;
    std::vector<NoteAction> heldActions_;
    std::vector<PhysicalKey> heldPhysicalKeys_;
    std::map<NoteAction, AudioCueRequest> freeInputCues_;
    std::map<NoteId, NotePresentationInfo> notePresentation_;
    std::vector<CompiledEffectCommand> effects_;
    ScrollAutomation scroll_;
    std::map<std::pair<EffectCommandType, std::string>, std::vector<std::size_t>> effectTracks_;
    std::uint64_t automationRevision_{1};
    std::vector<MeasureLinePresentationInfo> measureLines_;
    std::map<SoundId, std::filesystem::path> hitSoundFiles_;
    std::map<SoundId, std::vector<TimedSoundOverride>, std::less<>> soundOverrides_;
    std::uint64_t accuracySum_{};
    std::unique_ptr<IPlayResultCollector> resultCollector_;
    double minimumScrollMultiplier_{1};
    double minimumMeasureScrollMultiplier_{1};
    double minimumOverallSpeed_{1};
    std::size_t finalizedNoteCount_{};
    std::optional<NoteAccuracy> lastNoteAccuracy_;
    std::uint64_t presentationRevision_{1};
};

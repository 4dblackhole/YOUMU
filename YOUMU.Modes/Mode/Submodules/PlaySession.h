#pragma once
#include "Automation/InterpolationExpression.h"
#include "Automation/ScrollAutomation.h"
#include "Gauge/HpLevel.h"
#include "Gauge/IHpGauge.h"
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
    void SetHpGauges(std::span<const std::reference_wrapper<IHpGauge>> gauges);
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
    // Why the effects cannot be played (a Whole scroll curve ScrollAutomation cannot compile); the session keeps its
    // previous effects then.
    [[nodiscard]] std::optional<EditError> SetEffects(std::vector<CompiledEffectCommand> effects);
    const std::vector<CompiledEffectCommand> &Effects() const noexcept { return effects_; }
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
    bool IsHighlightActive(RhythmTime time) const;

    [[nodiscard]] NoteProcessResult ProcessInput(PhysicalKey physicalKey,
                                                         InputEdge edge,
                                                         RhythmTime time);
    [[nodiscard]] NoteProcessResult Update(
        RhythmTime time, std::span<const PhysicalKey> heldPhysicalKeys = {});
    // Update with the held keys as a set, as an attempt's clock step keeps them.
    [[nodiscard]] NoteProcessResult UpdateHolding(RhythmTime time, const PhysicalKeySet &heldKeys);
    // Judges a step of an earlier attempt on the same chart (JudgedSteps), with its sounds.
    [[nodiscard]] NoteProcessResult Repeat(const AttemptJudgedStep &judged);
    // The reference remains valid until the next evaluation or SetEffects.
    [[nodiscard]] const std::vector<AutomationValue> &EvaluateAutomation(
        RhythmTime time) const;
    [[nodiscard]] std::string_view AutomationError() const noexcept
    {
        return automation_.fault ? std::string_view{automation_.fault->text} : std::string_view{};
    }
    // The "file:line" prefix of AutomationError and the rest after it, for a display that names both.
    [[nodiscard]] std::string_view AutomationErrorLocation() const noexcept
    {
        return AutomationError().substr(0, automation_.fault ? automation_.fault->locationLength : 0);
    }
    [[nodiscard]] std::string_view AutomationErrorCause() const noexcept
    {
        const auto rest = AutomationError().substr(automation_.fault ? automation_.fault->locationLength : 0);
        return rest.starts_with(' ') ? rest.substr(1) : rest;
    }
    void Reset() noexcept;
    // The attempt's controls. Each call is one step of the log: the marker and what it does to the judgements together.
    // A shown pause menu turns HP off for the attempt; an invisible one (Debug) does not.
    void RecordPause(RhythmTime time, bool menuShown);
    void RecordResume(RhythmTime from, RhythmTime to);
    void RecordSkip(RhythmTime from, RhythmTime to);
    // Turns HP off, then undoes the judgements at or after `to`.
    void Rewind(RhythmTime from, RhythmTime to);
    // Ends every unfinished note as a MISS.
    void RetireRemaining(RhythmTime time);
    // Undoes the judgements at or after target without a control: the Debug seek backwards, which judges active HP
    // again and drops the replay (DropReplay).
    void RewindJudgements(RhythmTime target);
    // The chart file this session was made from (TryChartFileHash); the result keeps it with the replay. None for a
    // session made from a document.
    void SetChartHash(std::optional<std::string> hash) { chartHash_ = std::move(hash); }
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
    // The first automation failure: "file:line [target] cause" and the length of its "file:line" prefix.
    struct AutomationFault
    {
        std::string text;
        std::size_t locationLength{};
    };
    // What EvaluateAutomation last computed: a cache of a const query, kept for the next call at the same time.
    struct AutomationCache
    {
        std::optional<RhythmTime> time;
        std::vector<AutomationValue> values;
        std::vector<std::pair<std::size_t, std::size_t>> indices;
        std::vector<std::optional<double>> lastValues;
        std::optional<AutomationFault> fault;
    };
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
    std::optional<std::string> chartHash_;
    bool keepsReplay_{true};
    bool hpDisabled_{};
    void AccumulateAccuracy(const NoteProcessResult &result, bool keyPressed = false);
    void ResolveSoundOverrides(NoteProcessResult &result) const;
    [[nodiscard]] static InterpolationResult Interpolate(const CompiledEffectCommand &command,
                                                         RhythmTime time) noexcept;
    double EvaluateTrack(std::size_t effectIndex, std::size_t trackIndex, RhythmTime time) const;
    // Keeps only the first failure: "file:line [target] cause".
    void RecordAutomationError(const CompiledEffectCommand &effect, std::string_view cause) const;

    PlayOptions playOptions_;
    HpLevel hpLevel_;
    std::vector<std::reference_wrapper<IHpGauge>> hpGauges_; // Borrowed from the owning Scene.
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
    // style-allow(mutable): the cache of the const EvaluateAutomation; the session is used on one thread.
    mutable AutomationCache automation_;
    std::vector<MeasureLinePresentationInfo> measureLines_;
    std::map<SoundId, std::filesystem::path> hitSoundFiles_;
    std::map<SoundId, std::vector<TimedSoundOverride>, std::less<>> soundOverrides_;
    std::uint64_t accuracySum_{};
    std::unique_ptr<IPlayResultCollector> resultCollector_;
    double minimumScrollMultiplier_{1};
    double minimumMeasureScrollMultiplier_{1};
    std::size_t finalizedNoteCount_{};
    std::optional<NoteAccuracy> lastNoteAccuracy_;
    std::uint64_t presentationRevision_{1};
};

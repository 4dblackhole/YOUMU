#include "Automation/EffectValidation.h"
#include "Contract/ContractFailure.h"
#include "Mode/PlayGameMode.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

const AccuracyRange &PlaySession::AddAccuracyRange(AccuracyRange range)
{
    return accuracyRanges_.emplace_back(std::move(range));
}

ScrollGear &PlaySession::Gear() noexcept
{
    return gear_;
}

const ScrollGear &PlaySession::Gear() const noexcept
{
    return gear_;
}

bool PlaySession::HpFailed() const
{
    if (hp_ == nullptr || !CanUseHp())
        return false;
    const std::optional<HpGaugeState> judged = hp_->Judged();
    return judged && judged->applicable && !judged->passed;
}

std::size_t PlaySession::PlayableNoteCount() const noexcept
{
    std::size_t count = 0;
    for (const Lane &lane : gear_.Lanes()) count += lane.Notes().size();
    return count;
}

void PlaySession::SetTiming(ChartTiming timing)
{
    timing_.emplace(std::move(timing));
    ++presentationRevision_;
}

const ChartTiming &PlaySession::Timing() const
{
    if (!timing_)
        FailContract("A play session has no chart timing.");
    return *timing_;
}

void PlaySession::SetInputLayout(ModeInputLayout layout)
{
    std::map<NoteAction, std::size_t> actionLanes;
    for (const auto &binding : layout.bindings)
    {
        if (gear_.FindLane(binding.laneIndex) == nullptr)
            FailContract("Input binding refers to a missing lane: " + binding.id);
        const auto [existing, inserted] = actionLanes.emplace(binding.action, binding.laneIndex);
        if (!inserted && existing->second != binding.laneIndex)
            FailContract("An input action cannot target multiple lanes: " + binding.id);
    }
    for (const auto &[key, action] : inputMapping_)
        if (!actionLanes.empty() && !actionLanes.contains(action))
            FailContract("An input key has no matching action in the mode layout.");
    inputLayout_ = std::move(layout);
    actionLanes_ = std::move(actionLanes);
}

void PlaySession::SetInputMapping(std::map<PhysicalKey, NoteAction> mapping)
{
    for (const auto &[key, action] : mapping)
        if (!actionLanes_.empty() && !actionLanes_.contains(action))
            FailContract("An input key has no matching action in the mode layout.");
    for (const auto &[key, action] : mapping)
        if (key >= PhysicalKeySet::Capacity)
            FailContract("An input key must be a Virtual-Key below 256.");
    heldActions_.reserve(mapping.size());
    heldPhysicalKeys_.reserve(mapping.size());
    inputMapping_ = std::move(mapping);
    heldPhysicalKeys_.clear();
    heldActions_.clear();
}

void PlaySession::SetFreeInputCue(const NoteAction action, AudioCueRequest cue)
{
    freeInputCues_.insert_or_assign(action, std::move(cue));
}

std::optional<EditError> PlaySession::SetEffects(std::vector<CompiledEffectCommand> effects)
{
    auto scroll = ScrollAutomation::TryCreate(effects);
    if (auto *error = std::get_if<EditError>(&scroll))
        return std::move(*error);
    decltype(effectTracks_) tracks;
    double minimumOverall = 1;
    for (std::size_t i = 0; i < effects.size(); ++i)
    {
        tracks[{effects[i].command.Type(), std::string(EffectTarget(effects[i].command))}].push_back(i);
        if (effects[i].command.Type() == EffectCommandType::OverallSpeed)
            minimumOverall = std::min(minimumOverall, SmallestCheckedValue(effects[i].command));
    }
    for (auto &[key, indices] : tracks)
        std::ranges::stable_sort(indices, {}, [&effects](std::size_t i) { return effects[i].timing; });
    effects_ = std::move(effects);
    minimumOverallSpeed_ = minimumOverall;
    scroll_ = std::move(std::get<ScrollAutomation>(scroll));
    effectTracks_ = std::move(tracks);
    ++automationRevision_;
    ++presentationRevision_;
    return std::nullopt;
}

double PlaySession::OverallSpeedAt(const RhythmTime time) const
{
    const auto track = effectTracks_.find({EffectCommandType::OverallSpeed, std::string{}});
    if (track == effectTracks_.end())
        return 1;
    const auto &indices = track->second;
    const auto next = std::ranges::upper_bound(indices, time, {}, [this](std::size_t i) { return effects_[i].timing; });
    if (next == indices.begin())
        return 1;
    const auto &effect = effects_[*std::prev(next)];
    if (effect.duration <= RhythmDuration::zero())
        return effect.command.endValue;
    const auto progress =
        static_cast<double>((time - effect.timing).count()) / static_cast<double>(effect.duration.count());
    const auto sample = TryEvaluateInterpolation(effect.command, std::min(progress, 1.0));
    const auto *value = std::get_if<double>(&sample);
    return value != nullptr ? *value : effect.command.beginValue;
}

void PlaySession::SetMeasureLines(std::vector<MeasureLinePresentationInfo> measureLines)
{
    double minimum = 1;
    for (const auto &line : measureLines)
    {
        if (!std::isfinite(line.scrollMultiplier) || line.scrollMultiplier <= 0)
            FailContract("Measure-line scroll multiplier must be positive and finite.");
        minimum = std::min(minimum, line.scrollMultiplier);
    }
    std::ranges::stable_sort(measureLines, {}, &MeasureLinePresentationInfo::timing);
    measureLines_ = std::move(measureLines);
    minimumMeasureScrollMultiplier_ = minimum;
    ++presentationRevision_;
}

void PlaySession::SetHitSoundFiles(std::map<SoundId, std::filesystem::path> files)
{
    hitSoundFiles_ = std::move(files);
}

const std::map<SoundId, std::filesystem::path> &PlaySession::HitSoundFiles()
    const noexcept
{
    return hitSoundFiles_;
}

void PlaySession::SetSoundOverrides(SoundId source,
                                    std::vector<TimedSoundOverride> changes)
{
    std::ranges::stable_sort(changes, {}, &TimedSoundOverride::time);
    soundOverrides_.insert_or_assign(std::move(source), std::move(changes));
}

void PlaySession::ResolveSoundOverrides(NoteProcessResult &result) const
{
    // Query by each cue's timestamp, not render/update time. This also
    // handles held ticks emitted together and backward debug seeking.
    for (auto &cue : result.audioCues)
    {
        const auto found = soundOverrides_.find(cue.sound.View());
        if (found == soundOverrides_.end())
            continue;
        const auto &changes = found->second;
        const auto next =
            std::ranges::upper_bound(changes, cue.timelineTime, {}, &TimedSoundOverride::time);
        if (next != changes.begin())
            cue.sound = std::prev(next)->sound;
    }
}

const std::vector<MeasureLinePresentationInfo> &PlaySession::MeasureLines() const noexcept
{
    return measureLines_;
}

void PlaySession::SetNotePresentation(const NoteId noteId, NotePresentationInfo presentation)
{
    // Tick rules process chronological indices, including duplicate times
    // and negative-delay maps. Rendering uses the same processed prefix.
    std::ranges::sort(presentation.tickTimes);
    notePresentation_.insert_or_assign(noteId, std::move(presentation));
    ++presentationRevision_;
}

NoteVisualKind NotePresentationInfo::VisualNow(const INote &note) const noexcept
{
    const auto action = note.LastHitAction();
    if (!action)
        return visualKind;
    const auto found = std::ranges::find(lastHitVisuals, *action, &LastHitVisual::action);
    return found == lastHitVisuals.end() ? visualKind : found->visualKind;
}

const NotePresentationInfo *PlaySession::FindNotePresentation(const NoteId noteId) const noexcept
{
    const auto found = notePresentation_.find(noteId);
    return found == notePresentation_.end() ? nullptr : &found->second;
}

void PlaySession::SetNoteScrollMultiplier(NoteId noteId, double multiplier)
{
    if (!std::isfinite(multiplier) || multiplier <= 0)
        FailContract("Note scroll multiplier must be positive and finite.");
    minimumScrollMultiplier_ = std::min(minimumScrollMultiplier_, multiplier);
    if (auto found = notePresentation_.find(noteId); found != notePresentation_.end())
        found->second.scrollMultiplier = multiplier;
    ++presentationRevision_;
}

NoteProcessResult PlaySession::ProcessInput(const PhysicalKey physicalKey,
                                                    const InputEdge edge,
                                                    const RhythmTime time)
{
    return JudgeInput({time, physicalKey, edge}, std::nullopt);
}

NoteProcessResult PlaySession::Repeat(const AttemptJudgedStep &judged)
{
    if (const auto *clock = std::get_if<AttemptClock>(&judged.step))
        return UpdateHolding(clock->time, clock->heldKeys);
    // The judged steps are inputs and clock steps only.
    return JudgeInput(std::get<AttemptInput>(judged.step), judged.actionHeldAfter);
}

NoteProcessResult PlaySession::JudgeInput(const AttemptInput &edgeInput, const std::optional<bool> actionHeldAfter)
{
    const auto [time, physicalKey, edge] = edgeInput;
    NoteProcessResult result;
    const auto mapping = inputMapping_.find(physicalKey);
    const bool unknown = mapping == inputMapping_.end() || gear_.LaneCount() == 0;
    // The play is over once HP ran out: nothing after that step is judged or logged.
    if (unknown || hpRanOutAt_)
    {
        return result;
    }

    ApplyPhysicalInput(physicalKey, edge);
    const bool actionHeld = actionHeldAfter.value_or(std::ranges::any_of(
        heldPhysicalKeys_, [&](auto key) { return inputMapping_.at(key) == mapping->second; }));
    const RhythmInputEvent input{time, mapping->second, physicalKey, edge, actionHeld};
    judgementHistory_.push_back({attempt_.Add(AttemptInput{time, physicalKey, edge}), actionHeld});
    result = RouteLaneInput(input);
    RefreshHeldActions();
    AccumulateAccuracy(result, time, edge == InputEdge::Pressed);

    // Free-input feedback is deliberately separate from note-owned cues.
    // Therefore an early/out-of-range big note can play a normal Don/Kat
    // sound but never leaks the large-note sound reserved for its first
    // accepted Good-or-better transition.
    const bool noteAccepted =
        std::ranges::any_of(result.events, [](const NoteEvent &event) {
            return event.type == NoteEventType::HitAccepted ||
                   event.type == NoteEventType::TickAccepted;
        });
    if (edge == InputEdge::Pressed && result.audioCues.empty() && !noteAccepted)
    {
        const auto cue = freeInputCues_.find(mapping->second);
        if (cue != freeInputCues_.end())
        {
            AudioCueRequest request = cue->second;
            request.timelineTime = time;
            result.audioCues.push_back(std::move(request));
        }
    }
    ResolveSoundOverrides(result);
    return result;
}

NoteProcessResult PlaySession::RouteLaneInput(const RhythmInputEvent &input)
{
    // Sessions assembled directly without a mode layout retain their single-lane route.
    const std::size_t laneIndex = actionLanes_.empty() ? 0 : actionLanes_.at(input.action);
    auto *lane = gear_.FindLane(laneIndex);
    if (lane == nullptr)
        FailContract("The mapped input lane is no longer present.");
    return lane->ProcessInput(input, heldActions_);
}

NoteProcessResult PlaySession::Update(
    const RhythmTime time, const std::span<const PhysicalKey> heldPhysicalKeys)
{
    const auto before = HeldKeySet();
    ResolveHeldActions(heldPhysicalKeys);
    return UpdateNotes(time, before);
}

NoteProcessResult PlaySession::UpdateHolding(const RhythmTime time, const PhysicalKeySet &heldKeys)
{
    const auto before = HeldKeySet();
    ResolveHeldActions(heldKeys);
    return UpdateNotes(time, before);
}

NoteProcessResult PlaySession::UpdateNotes(const RhythmTime time, const PhysicalKeySet &heldBefore)
{
    if (hpRanOutAt_)
        return {};
    NoteProcessResult result = gear_.Update(time, heldActions_);
    // Do not record every unlimited-loop update. Keep only the ones that judged something or whose held keys the
    // steps before do not give, which is enough to judge the attempt again, long-note ticks included.
    const auto held = HeldKeySet();
    if (!result.events.empty() || !result.finalizedAccuracies.empty() || held != heldBefore)
        judgementHistory_.push_back({attempt_.Add(AttemptClock{time, held})});
    AccumulateAccuracy(result, time);
    ResolveSoundOverrides(result);
    return result;
}
void PlaySession::ApplyPhysicalInput(const PhysicalKey key, const InputEdge edge)
{
    const auto held = std::ranges::find(heldPhysicalKeys_, key);
    if (edge == InputEdge::Pressed && held == heldPhysicalKeys_.end())
        heldPhysicalKeys_.push_back(key);
    else if (edge == InputEdge::Released && held != heldPhysicalKeys_.end())
        heldPhysicalKeys_.erase(held);
}

void PlaySession::ResolveHeldActions(const std::span<const PhysicalKey> heldPhysicalKeys)
{
    PhysicalKeySet held;
    for (const auto &[key, action] : inputMapping_)
        if (std::ranges::find(heldPhysicalKeys, key) != heldPhysicalKeys.end())
            held.Insert(key);
    ResolveHeldActions(held);
}
void PlaySession::ResolveHeldActions(const PhysicalKeySet &keys)
{
    heldPhysicalKeys_.clear();
    for (const auto &[key, action] : inputMapping_)
        if (keys.Contains(key))
            heldPhysicalKeys_.push_back(key);
    RefreshHeldActions();
}
PhysicalKeySet PlaySession::HeldKeySet() const
{
    PhysicalKeySet held;
    for (const auto key : heldPhysicalKeys_)
        held.Insert(key);
    return held;
}
void PlaySession::RefreshHeldActions()
{
    std::ranges::sort(heldPhysicalKeys_);
    heldActions_.clear();
    for (const auto key : heldPhysicalKeys_)
        heldActions_.push_back(inputMapping_.at(key));
    std::ranges::sort(heldActions_);
    const auto duplicates = std::ranges::unique(heldActions_);
    heldActions_.erase(duplicates.begin(), duplicates.end());
}

void PlaySession::Reset() noexcept
{
    ResetNoteState();
    if (resultCollector_)
        resultCollector_->Reset();
    judgementHistory_.clear();
    attempt_.Clear();
    keepsReplay_ = true;
    hpDisabled_ = false;
}
void PlaySession::ResetNoteState(bool resetHp) noexcept
{
    if (resetHp)
    {
        if (hp_ != nullptr)
            hp_->Reset();
        hpRanOutAt_.reset();
    }
    gear_.Reset();
    heldPhysicalKeys_.clear();
    heldActions_.clear();
    accuracySum_ = 0;
    finalizedNoteCount_ = 0;
    lastNoteAccuracy_.reset();
    ++automationRevision_;
}

void PlaySession::AccumulateAccuracy(const NoteProcessResult &result, const RhythmTime time, bool keyPressed)
{
    const bool countsHp = hp_ != nullptr && !hpDisabled_;
    if (countsHp)
        hp_->Consume(result, keyPressed);
    if (resultCollector_) resultCollector_->Consume(result, keyPressed);
    for (const NoteAccuracy &accuracy : result.finalizedAccuracies)
    {
        accuracySum_ += accuracy.Score().Units();
        ++finalizedNoteCount_;
        lastNoteAccuracy_ = accuracy;
    }
    // The chosen gauge ended with this step: the notes left are missed here and the play is over (HP-01).
    if (!countsHp || hpRanOutAt_ || !hp_->RanOut())
        return;
    hpRanOutAt_ = time;
    RetireNotes(time);
}

std::optional<double> PlaySession::AccuracyRate() const noexcept
{
    const auto accuracy = Accuracy();
    return accuracy ? std::optional{accuracy->Rate()} : std::nullopt;
}

std::optional<AccuracyScore> PlaySession::Accuracy() const noexcept
{
    return finalizedNoteCount_ == 0 ? std::nullopt
        : std::optional{AccuracyScore::Average(accuracySum_, finalizedNoteCount_)};
}

std::uint32_t PlaySession::Score() const noexcept
{
    return AccuracyScore::Average(accuracySum_, PlayableNoteCount()).Units();
}

PlayStatistics PlaySession::Statistics() const noexcept
{
    return resultCollector_ ? resultCollector_->Statistics() : PlayStatistics{};
}

std::size_t PlaySession::FinalizedNoteCount() const noexcept
{
    return finalizedNoteCount_;
}

void PlaySession::SetResultCollector(std::unique_ptr<IPlayResultCollector> collector)
{
    resultCollector_ = std::move(collector);
}
void PlaySession::SetResultInitialTime(RhythmTime time) noexcept
{
    if (resultCollector_) resultCollector_->SetInitialTime(time);
}
std::vector<AttemptJudgedStep> PlaySession::JudgedSteps() const
{
    std::vector<AttemptJudgedStep> steps;
    steps.reserve(judgementHistory_.size());
    for (const auto &judged : judgementHistory_)
        steps.push_back({attempt_.Steps()[judged.index], judged.actionHeldAfter});
    return steps;
}
std::unique_ptr<IPlayResult> PlaySession::TakeResult(const PlayEndReason reason, const RhythmTime time,
                                                     const RhythmDuration localOffsetChange)
{
    if (!resultCollector_)
        FailContract("The mode has no result collector.");
    PlayOutcome outcome{.endReason = reason, .endTime = time, .score = Score(), .controls = attempt_.Controls()};
    std::span<const HpHistoryPoint> points;
    if (hp_ != nullptr)
    {
        const auto gauges = hp_->States();
        outcome.hpGauges.assign(gauges.begin(), gauges.end());
        outcome.judgedHpGauge = hp_->Judged().value_or(HpGaugeState{}).kind;
        points = hp_->JudgedHistory();
    }
    // The curve of the gauge that decides the result.
    if (!outcome.hpGauges.empty())
        outcome.hpHistory.emplace(points.begin(), points.end());
    else if (recordedHp_)
    {
        outcome.hpGauges = std::move(recordedHp_->gauges);
        outcome.judgedHpGauge = recordedHp_->judged;
        outcome.hpHistory = std::move(recordedHp_->history);
        recordedHp_.reset();
    }
    // The history names steps of the log that leaves here.
    judgementHistory_.clear();
    AttemptLog log = std::exchange(attempt_, {});
    if (keepsReplay_)
        outcome.replay = AttemptReplay{std::move(log), KeysOf(inputLayout_), localOffsetChange};
    outcome.chartVersion = chartVersion_;
    return resultCollector_->TakeResult(std::move(outcome));
}

const std::optional<NoteAccuracy> &PlaySession::LastNoteAccuracy() const noexcept
{
    return lastNoteAccuracy_;
}

#include "Editing/ChartEditor.h"
#include "Automation/AutomationCurves.h"
#include "Automation/EffectCommandKinds.h"
#include "Automation/EffectValidation.h"
#include "Catalog/ChartHash.h"
#include "Contract/ContractFailure.h"
#include "Model/Submodules/LongNotePairing.h"
#include "Parsing/ChartParser.h"
#include "Utf8/Utf8.h"
#include "Utility/SharedFile.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <locale>
#include <set>
#include <span>
#include <sstream>
#include <variant>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

namespace
{
// A number in the shortest text that reads back as the same double (0.9, not 0.90000000000000002). Fixed
// notation, so every reader of the chart files takes it without an exponent.
struct Shortest
{
    double value;
};
std::ostream &operator<<(std::ostream &out, const Shortest number)
{
    char text[400]; // The longest fixed form of a double (1.8e308) has 309 digits.
    const auto result = std::to_chars(text, text + sizeof(text), number.value, std::chars_format::fixed);
    return out.write(text, result.ptr - text);
}

std::string Fraction(const Rational &value)
{
return std::to_string(value.Numerator()) + "/" + std::to_string(value.Denominator());
}

void Advance(std::ostream &out, std::int64_t &measure, std::int64_t destination,
         const std::vector<std::int64_t> &breaks = {})
{
if (destination < 0 || destination >= MaximumMeasureCount)
    FailContract("A chart may contain at most 100,000 measures.");
while (measure < destination)
{
    ++measure;
    out << (std::ranges::find(breaks, measure) != breaks.end() ? "---\n" : "--\n");
}
}

// Writes the whole text; false when the file cannot be created or written.
[[nodiscard]] bool WriteFile(const std::filesystem::path &path, const std::string &text)
{
std::ofstream file(path, std::ios::binary | std::ios::trunc);
file.write(text.data(), static_cast<std::streamsize>(text.size()));
file.close();
return static_cast<bool>(file);
}

// Two files of one save must not be one file: by name (ignoring case) or on disk. A path the user typed may not
// resolve, so every failure is a value.
std::optional<EditError> CheckSavePaths(std::span<const std::filesystem::path> paths)
{
std::vector<std::filesystem::path> resolved;
resolved.reserve(paths.size());
for (const auto &path : paths)
{
    std::error_code error;
    auto absolute = std::filesystem::absolute(path, error);
    if (!error)
        absolute = std::filesystem::weakly_canonical(absolute, error);
    if (error)
        return EditError{"Could not resolve editor save paths."};
    resolved.push_back(std::move(absolute));
}
// One file seen through two paths; a path that does not exist yet is no file.
const auto sameFile = [](const std::filesystem::path &left, const std::filesystem::path &right) {
    std::error_code error;
    const bool same = std::filesystem::equivalent(left, right, error);
    return same && !error;
};
for (std::size_t i = 0; i < paths.size(); ++i)
    for (std::size_t j = 0; j < i; ++j)
    {
#ifdef _WIN32
        const auto comparison = CompareStringOrdinal(resolved[i].c_str(), -1, resolved[j].c_str(), -1, TRUE);
        if (comparison == 0)
            return EditError{"Could not compare editor save paths."};
        const bool sameName = comparison == CSTR_EQUAL;
#else
        const bool sameName = resolved[i] == resolved[j];
#endif
        if (sameName || sameFile(paths[i], paths[j]))
            return EditError{"YMP, YME, YMM and their recovery files must have distinct save paths."};
    }
return std::nullopt;
}

void WritePosition(std::ostream &out, MusicalPosition p)
{
if (p.measure < 0 || p.measure >= MaximumMeasureCount)
    FailContract("An effect must use a measure in 0..99,999.");
out << p.measure + 1 << ", " << Fraction(p.fraction);
}
std::string_view EffectSection(EffectCommandType type)
{
    if (IsSpeedEffect(type)) return "Speed";
    if (type == EffectCommandType::SyncopationZone || type == EffectCommandType::Highlight || type == EffectCommandType::MeasureLineVisible) return "Zone";
    return "Sounds";
}

void WriteEffect(std::ostream &out, const EffectCommand &c)
{
WritePosition(out, c.position);
if (c.endPosition) { out << ", Area, "; WritePosition(out, *c.endPosition); }
out << ", #";
const auto &kind = EffectCommandKindFor(c.Type());
kind.WriteCommand(out, c);
if (!kind.TakesValues())
    kind.WriteStateOptions(out, c);
else if (c.endPosition)
{
    const std::string_view curve = CurveName(c.curve);
    if (curve.empty()) FailContract("Area requires a registered or built-in curve.");
    out << ", From=" << Shortest{c.beginValue} << ", To=" << Shortest{c.endValue} << ", Curve=" << curve;
}
else out << ", Value=" << Shortest{c.endValue};
out << '\n';
}

double MinimumEndpointSpeed(const auto &commands, const MusicalTimeline &timeline)
{
double minimum = 1;
for (const auto &[position, command] : commands)
    if (command.Type() == EffectCommandType::NoteSpeed && timeline.IsEffectActive(command))
        minimum = std::min({minimum, command.beginValue, command.endValue});
return minimum;
}

// Each active command's position compiled on `timeline` (an inactive one's entry is zero and not read), so the
// effect index and CompileEffects share one compile of each.
std::vector<RhythmTime> CompiledBegins(const std::vector<EffectCommand> &commands, const MusicalTimeline &timeline)
{
std::vector<RhythmTime> begins;
begins.reserve(commands.size());
for (const auto &command : commands)
    begins.push_back(timeline.IsEffectActive(command) ? timeline.Compile(command.position) : RhythmTime{});
return begins;
}

// The command of `type` in effect at `time`, or none.
const EffectCommand *FindIndexedEffect(const auto &index, EffectCommandType type, RhythmTime time)
{
const auto next = index.upper_bound({type, time});
if (next == index.begin() || std::prev(next)->first.first != type)
    return nullptr;
return std::prev(next)->second;
}

// The command of `type` in effect at `position`, or none.
const EffectCommand *FindIndexedEffect(const auto &index, const MusicalTimeline &timeline, EffectCommandType type,
                                       MusicalPosition position)
{
return FindIndexedEffect(index, type, timeline.Compile(position));
}

// The note speed compiled at `position`, 1 without a command. `time` is `position` compiled on `timeline` (a note's
// timing), so the notes of a whole chart are not compiled again. A compiled speed is note data, not a display value:
// a curve with no value there, or a speed that is not positive and finite, stops the edit.
std::variant<double, EditError> IndexedNoteSpeed(const auto &index, const MusicalTimeline &timeline,
                                                 MusicalPosition position, RhythmTime time)
{
const auto *command = FindIndexedEffect(index, EffectCommandType::NoteSpeed, time);
if (command == nullptr)
    return 1.0;
const auto sample = timeline.TryEffectValueAt(*command, position);
if (const auto *fault = std::get_if<InterpolationFault>(&sample))
    return EditError{std::string(InterpolationFaultMessage(*fault))};
const double speed = std::get<double>(sample);
if (!std::isfinite(speed) || speed <= 0)
    return EditError{"Combined note speed must be positive and finite."};
return speed;
}

bool IsValidPosition(MusicalPosition position, const MusicalTimeline &timeline)
{
return position.measure >= 0 && position.measure < MaximumMeasureCount && position.fraction >= Rational{} &&
    position.fraction < timeline.MeasureLength(position.measure);
}

std::optional<EditError> CheckNote(const PatternNote &note, const EffectDocument &effects,
                                   const MusicalTimeline &timeline)
{
if (!IsValidPosition(note.position, timeline))
    return EditError{"Note is outside its measure."};
if (!note.hitSound.empty() && !effects.hitSounds.contains(note.hitSound))
    return EditError{"Note references an undefined YME hit sound index."};
return std::nullopt;
}

// The YMP ActionType values that name the long-note endpoints (Docs/Formats/Ymp.md).
constexpr int YmpLongNoteStartAction = 1;
constexpr int YmpLongNoteEndAction = 2;

[[nodiscard]] LongNoteEndpoint EndpointOf(const PatternNote &note)
{
if (note.actionType == YmpLongNoteStartAction)
    return LongNoteEndpoint::Head;
if (note.actionType == YmpLongNoteEndAction)
    return LongNoteEndpoint::Tail;
return LongNoteEndpoint::None;
}

[[nodiscard]] bool IsUsableBackgroundOffset(double offset)
{
return std::isfinite(offset) && std::abs(offset) <= std::numeric_limits<float>::max() / 4.0;
}

// A delay may sit exactly on a measure end, which is outside the measure's note range.
[[nodiscard]] bool IsMeasureEndDelay(const TimingDirective &directive, const MusicalTimeline &timeline)
{
if (directive.type != TimingDirectiveType::DelayMilliseconds)
    return false;
const MusicalPosition position = directive.position;
if (position.measure < 0 || position.measure >= MaximumMeasureCount)
    return false;
return position.fraction == timeline.MeasureLength(position.measure);
}

// The header's one rule: the BG stays in the song folder's BG folder at a usable offset.
std::optional<EditError> CheckBackground(const PatternDocument &pattern)
{
const auto background = pattern.backgroundFile.lexically_normal();
const bool escapesBackgroundFolder =
    background.has_root_path() || std::ranges::find(background, std::filesystem::path{".."}) != background.end();
if (escapesBackgroundFolder || !IsUsableBackgroundOffset(pattern.backgroundOffsetX) ||
    !IsUsableBackgroundOffset(pattern.backgroundOffsetY))
    return EditError{"Background requires a path relative to the song folder's BG folder and finite 2D offsets."};
return std::nullopt;
}

// The first rule the documents break, checked before an edit publishes anything.
std::optional<EditError> CheckDocument(const PatternDocument &pattern, const EffectDocument &effects,
                                       const MusicalTimeline &timeline)
{
if (auto error = CheckBackground(pattern))
    return error;
const auto validPosition = [&timeline](MusicalPosition p) {
    return IsValidPosition(p, timeline);
};
for (const auto &note : pattern.notes)
    if (auto error = CheckNote(note, effects, timeline))
        return error;
for (const auto &directive : pattern.timing)
    if (!validPosition(directive.position) && !IsMeasureEndDelay(directive, timeline))
        return EditError{"Move the out-of-measure timing directive before changing this signature."};
if (auto error = CheckEffectDocument(effects))
    return error;
return CheckEffectPositions(effects, timeline);
}
} // namespace

ChartEditor::ChartEditor(Unchecked, PatternDocument pattern, EffectDocument effects, RhythmDuration runtimeOffset,
                         MusicalTimeline timeline)
: pattern_(std::move(pattern)), effects_(std::move(effects)), runtimeOffset_(runtimeOffset),
  timeline_(std::move(timeline))
{
if (effects_.sourcePath.empty() && !pattern_.sourcePath.empty())
    effects_.sourcePath = pattern_.sourcePath.parent_path() / (pattern_.effectFile.empty()
        ? std::filesystem::path(pattern_.sourcePath.stem().wstring() + L".yme") : pattern_.effectFile);
}

std::variant<ChartEditor, EditError> ChartEditor::TryCreate(PatternDocument pattern, EffectDocument effects,
                                                            RhythmDuration runtimeOffset)
{
auto built = Build(std::move(pattern), std::move(effects), runtimeOffset);
if (auto *const opened = std::get_if<ChartEditor>(&built))
    opened->savedFiles_ = opened->FilesOf(opened->Pattern());
return built;
}

std::variant<ChartEditor, EditError> ChartEditor::Build(PatternDocument pattern, EffectDocument effects,
                                                        const RhythmDuration runtimeOffset)
{
auto timeline = MusicalTimeline::TryCreate(pattern, runtimeOffset);
if (auto *rejection = std::get_if<TimelineRejection>(&timeline))
    return std::move(rejection->error);
ChartEditor created(Unchecked{}, std::move(pattern), std::move(effects), runtimeOffset,
                    std::move(std::get<MusicalTimeline>(timeline)));
if (auto error = created.Finish())
    return std::move(*error);
return std::move(created);
}

std::optional<EditError> ChartEditor::Finish()
{
if (auto error = TryResolveEffectInterpolations(effects_))
    return error;
if (auto error = CheckDocument(pattern_, effects_, timeline_))
    return error;
const auto begins = CompiledBegins(effects_.commands, timeline_);
auto scroll = ScrollAutomation::TryCreate(timeline_.CompileEffects(effects_, begins));
if (auto *error = std::get_if<EditError>(&scroll))
    return std::move(*error);
scroll_ = std::move(std::get<ScrollAutomation>(scroll));
return InitializeEventTrees(begins);
}

std::optional<EditError> ChartEditor::InitializeEventTrees(const std::span<const RhythmTime> begins)
{
for (auto &directive : pattern_.timing)
    timingTree_.emplace(directive.position, std::move(directive));
for (std::size_t i = 0; i < effects_.commands.size(); ++i)
{
    auto &command = effects_.commands[i];
    const auto entry = effectTree_.emplace(command.position, std::move(command));
    if (timeline_.IsEffectActive(entry->second))
        effectIndex_.insert_or_assign({entry->second.Type(), begins[i]}, &entry->second);
}
for (auto &change : effects_.hitSoundChanges)
    soundChangeTree_.emplace(change.position, std::move(change));
// Endpoints bound built-in curves; the speed index also covers custom curves.
minimumScrollMultiplier_ = MinimumEndpointSpeed(effectTree_, timeline_);
pattern_.timing.clear();
effects_.commands.clear();
effects_.hitSoundChanges.clear();

std::ranges::stable_sort(pattern_.notes, {}, &PatternNote::position);
for (const auto &note : pattern_.notes)
{
    if (note.sourceOrder == std::numeric_limits<std::size_t>::max())
        FailContract("Note ID space exhausted.");
    nextNoteId_ = std::max(nextNoteId_, note.sourceOrder + 1);
}
std::set<std::size_t> assigned;
for (auto &source : pattern_.notes)
{
    if (!assigned.insert(source.sourceOrder).second)
    {
        if (nextNoteId_ == std::numeric_limits<std::size_t>::max())
            FailContract("Note ID space exhausted.");
        source.sourceOrder = nextNoteId_++;
    }
    auto compiled = CompileNote(std::move(source));
    if (auto *error = std::get_if<EditError>(&compiled))
        return std::move(*error);
    auto &note = std::get<CompiledPatternNote>(compiled);
    const auto id = note.note.sourceOrder;
    const NoteKey key{note.note.position, id};
    noteKeys_.emplace(id, key);
    auto entry = noteTree_.emplace(key, std::move(note)).first;
    timeIndex_.emplace(TimeKey{entry->second.timing, id}, &entry->second);
    noteSpeedIndex_.emplace(entry->second.scrollMultiplier, id);
    tailCount_ += entry->second.note.actionType == LongNoteTailAction;
    if (entry->second.note.actionType == 1 || entry->second.note.actionType == 2)
        longEndpoints_.emplace(key, id);
}
longPartners_ = BuildLongPartners();
pattern_.notes.clear();
return std::nullopt;
}

ChartEditor::ChartEditor(const ChartEditor &source)
: ChartEditor(Unchecked{}, source.Pattern(), source.Effects(), source.runtimeOffset_, source.timeline_)
{
// The source passed these checks when it was made; its copy failing them is a programming error.
if (const auto error = Finish())
    FailContract("A copied chart failed the checks its source passed: " + error->message);
nextNoteId_ = source.nextNoteId_;
audioSourceRevision_ = source.audioSourceRevision_;
dirty_ = source.dirty_;
revision_ = source.revision_;
music_ = source.music_;
savedMusic_ = source.savedMusic_;
savedFiles_ = source.savedFiles_;
undo_ = source.undo_;
redo_ = source.redo_;
historyState_ = source.historyState_;
savedHistoryState_ = source.savedHistoryState_;
nextHistoryState_ = source.nextHistoryState_;
}

ChartEditor &ChartEditor::operator=(const ChartEditor &source)
{
if (this != &source)
{
    ChartEditor replacement(source);
    *this = std::move(replacement);
}
return *this;
}

std::map<std::size_t, std::size_t> ChartEditor::BuildLongPartners(
std::span<const std::size_t> excluded, std::span<const CompiledPatternNote> replacements) const
{
const std::set<std::size_t> excludedIds(excluded.begin(), excluded.end());
std::map<std::size_t, const CompiledPatternNote *> replacementSources;
for (const auto &note : replacements)
    replacementSources.emplace(note.note.sourceOrder, &note);
// Property edits stage only long endpoints. The existing add/delete paths
// traverse their source tree directly and allocate no endpoint copy.
decltype(longEndpoints_) changedEndpoints;
const auto *endpoints = &longEndpoints_;
if (!replacements.empty())
{
    changedEndpoints = longEndpoints_;
    std::erase_if(changedEndpoints, [&](const auto &entry) { return excludedIds.contains(entry.second); });
    for (const auto &note : replacements)
        if (note.note.actionType != 0)
            changedEndpoints.emplace(NoteKey{note.note.position, note.note.sourceOrder}, note.note.sourceOrder);
    endpoints = &changedEndpoints;
}
const auto source = [&](std::size_t id) -> const CompiledPatternNote &
{
    const auto changed = replacementSources.find(id);
    return changed != replacementSources.end() ? *changed->second : noteTree_.at(noteKeys_.at(id));
};
// The endpoints in authored order, paired by the long-note rule play uses (Model/Submodules/LongNotePairing.h); the
// chart is one lane. Every pair is kept, an Overlapped one too, so selection and deletion take a long note whole.
// Ordinary notes never require this traversal.
std::vector<std::size_t> ids;
std::vector<LongNoteMark> marks;
ids.reserve(endpoints->size());
marks.reserve(endpoints->size());
for (const auto &[key, id] : *endpoints)
{
    if (replacements.empty() && excludedIds.contains(id))
        continue;
    const auto &note = source(id);
    ids.push_back(id);
    marks.push_back({EndpointOf(note.note), note.note.keyType, note.timing});
}
const auto roles = ResolveLongNotes(marks);
std::map<std::size_t, std::size_t> pairs;
for (std::size_t i = 0; i < roles.size(); ++i)
    if (roles[i].partner)
        pairs.emplace(ids[i], ids[*roles[i].partner]);
return pairs;
}

std::variant<CompiledPatternNote, EditError> ChartEditor::CompileNote(PatternNote note) const
{
if (!IsValidPosition(note.position, timeline_))
    return EditError{"Note is outside its measure."};
if (auto error = timeline_.CheckPosition(note.position))
    return std::move(*error);
const auto time = timeline_.Compile(note.position);
const auto speed = IndexedNoteSpeed(effectIndex_, timeline_, note.position, time);
if (const auto *error = std::get_if<EditError>(&speed))
    return *error;
const bool active = timeline_.IsPositionActive(note.position);
return CompiledPatternNote{std::move(note), time, std::get<double>(speed), active};
}

const std::vector<TimingDirective> &ChartEditor::Timing() const
{
if (timingDirty_)
{
    std::vector<TimingDirective> snapshot;
    snapshot.reserve(timingTree_.size());
    for (const auto &[position, directive] : timingTree_)
        snapshot.push_back(directive);
    pattern_.timing = std::move(snapshot);
    timingDirty_ = false;
}
return pattern_.timing;
}

const PatternDocument &ChartEditor::Pattern() const
{
static_cast<void>(Timing());
if (patternNotesDirty_)
{
    std::vector<PatternNote> snapshot;
    snapshot.reserve(noteTree_.size());
    for (const auto &[key, note] : noteTree_)
        snapshot.push_back(note.note);
    pattern_.notes = std::move(snapshot);
    patternNotesDirty_ = false;
}
return pattern_;
}

const EffectDocument &ChartEditor::Effects() const
{
if (effectsDirty_)
{
    std::vector<EffectCommand> commands;
    std::vector<HitSoundChange> changes;
    commands.reserve(effectTree_.size());
    changes.reserve(soundChangeTree_.size());
    for (const auto &[position, command] : effectTree_)
        commands.push_back(command);
    for (const auto &[position, change] : soundChangeTree_)
        changes.push_back(change);
    effects_.commands = std::move(commands);
    effects_.hitSoundChanges = std::move(changes);
    effectsDirty_ = false;
}
return effects_;
}

const std::vector<CompiledPatternNote> &ChartEditor::Notes() const
{
if (notesDirty_)
{
    std::vector<CompiledPatternNote> snapshot;
    snapshot.reserve(timeIndex_.size());
    for (const auto &[time, note] : timeIndex_)
        snapshot.push_back(*note);
    notes_ = std::move(snapshot);
    notesDirty_ = false;
}
return notes_;
}

void ChartEditor::VisitNotes(const std::function<void(const CompiledPatternNote &)> &visit) const
{
    for (const auto &[time, note] : timeIndex_)
        visit(*note);
}

const EffectCommand *ChartEditor::ActiveEffect(EffectCommandType type, MusicalPosition position) const
{
return FindIndexedEffect(effectIndex_, timeline_, type, position);
}

std::optional<std::pair<RhythmTime, RhythmTime>> ChartEditor::NoteTimeRange() const
{
if (timeIndex_.empty())
    return std::nullopt;
return std::pair{timeIndex_.begin()->first.first, timeIndex_.rbegin()->first.first};
}

void ChartEditor::IncludeLongNotePartners(std::vector<const CompiledPatternNote *> &notes) const
{
// Pairs are symmetric, so the partners of the notes found by the range are all that is missing.
const auto found = notes.size();
for (std::size_t i = 0; i < found; ++i)
    if (const auto partner = longPartners_.find(notes[i]->note.sourceOrder); partner != longPartners_.end())
        notes.push_back(&noteTree_.at(noteKeys_.at(partner->second)));
// A source ID names one note, so equal keys are the same pointer and land next to each other.
std::ranges::sort(notes, [](const auto *a, const auto *b) {
    return TimeKey{a->timing, a->note.sourceOrder} < TimeKey{b->timing, b->note.sourceOrder};
});
const auto repeated = std::ranges::unique(notes);
notes.erase(repeated.begin(), repeated.end());
}

void ChartEditor::NotesInMeasures(std::int64_t begin, std::int64_t end,
                                  std::vector<const CompiledPatternNote *> &notes) const
{
notes.clear();
if (end <= begin)
    return;
for (auto it = noteTree_.lower_bound({{begin, {}}, 0});
     it != noteTree_.end() && it->first.first.measure < end; ++it)
    notes.push_back(&it->second);
EnsureLongIntervalIndices();
longMeasureIntervals_.Visit(begin, end - 1,
                            [&](std::size_t head) { notes.push_back(&noteTree_.at(noteKeys_.at(head))); });
IncludeLongNotePartners(notes);
}

void ChartEditor::NotesInTimeRange(RhythmTime begin, RhythmTime end,
                                   std::vector<const CompiledPatternNote *> &notes) const
{
notes.clear();
if (end < begin)
    return;
for (auto it = timeIndex_.lower_bound({begin, 0}); it != timeIndex_.end() && it->first.first <= end; ++it)
    notes.push_back(it->second);
EnsureLongIntervalIndices();
longTimeIntervals_.Visit(begin, end,
                         [&](std::size_t head) { notes.push_back(&noteTree_.at(noteKeys_.at(head))); });
IncludeLongNotePartners(notes);
}

void ChartEditor::EnsureLongIntervalIndices() const
{
if (longIntervalRevision_ == revision_)
    return;
std::vector<IntervalIndex<RhythmTime, std::size_t>::Entry> times;
std::vector<IntervalIndex<std::int64_t, std::size_t>::Entry> measures;
times.reserve(longPartners_.size() / 2);
measures.reserve(longPartners_.size() / 2);
for (const auto &[head, tail] : longPartners_)
{
    const auto &a = noteTree_.at(noteKeys_.at(head));
    if (a.note.actionType != 1)
        continue;
    const auto &b = noteTree_.at(noteKeys_.at(tail));
    times.push_back({a.timing, b.timing, head});
    measures.push_back({a.note.position.measure, b.note.position.measure, head});
}
longTimeIntervals_.Assign(std::move(times));
longMeasureIntervals_.Assign(std::move(measures));
longIntervalRevision_ = revision_;
}

void ChartEditor::InvalidateNoteSnapshots() noexcept
{
patternNotesDirty_ = notesDirty_ = true;
dirty_ = true;
++revision_;
}

std::optional<EditError> ChartEditor::ReplaceHeader(PatternDocument header)
{
// The other metadata is timing, judgement or files: Replace builds the chart again for those.
if (!ChangesHeaderAlone(header))
    return EditError{"Only the name, makers, tags and BG change the header alone."};
if (auto error = CheckBackground(header))
    return error;
auto history = HeaderHistory(header);
RestoreHeader(header);
CommitHistory(history);
return std::nullopt;
}

std::optional<EditError> ChartEditor::Replace(PatternDocument pattern, EffectDocument effects)
{
auto created = Build(std::move(pattern), std::move(effects), runtimeOffset_);
if (auto *error = std::get_if<EditError>(&created))
    return std::move(*error);
auto &replacement = std::get<ChartEditor>(created);
auto history = ReplacementHistory(replacement);
PublishReplacement(std::move(replacement));
CommitHistory(history);
return std::nullopt;
}

// History restores states that passed the checks when they were recorded; one failing them now is a programming error.
void ChartEditor::ReplaceData(PatternDocument pattern, EffectDocument effects)
{
auto created = Build(std::move(pattern), std::move(effects), runtimeOffset_);
if (const auto *error = std::get_if<EditError>(&created))
    FailContract("A recorded chart state failed its checks again: " + error->message);
PublishReplacement(std::move(std::get<ChartEditor>(created)));
}

void ChartEditor::PublishReplacement(ChartEditor &&replacement)
{
const bool sourcesChanged = replacement.pattern_.sourcePath != pattern_.sourcePath ||
    replacement.effects_.sourcePath != effects_.sourcePath || replacement.effects_.hitSounds != effects_.hitSounds;
replacement.audioSourceRevision_ = audioSourceRevision_ + sourcesChanged;
replacement.nextNoteId_ = std::max(nextNoteId_, replacement.nextNoteId_);
replacement.dirty_ = true;
replacement.revision_ = revision_ + 1;
TransferHistory(replacement);
// The song's YMM is not part of the chart the replacement was made from.
replacement.music_ = std::move(music_);
replacement.savedMusic_ = std::move(savedMusic_);
replacement.savedFiles_ = std::move(savedFiles_);
*this = std::move(replacement);
}

std::optional<EditError> ChartEditor::ReplaceTiming(std::vector<TimingDirective> timing)
{
// Only the timing map and timestamp-dependent caches change. Note IDs,
// musical-position trees, long-note pairs and sound sources keep their ownership.
PatternDocument timingPattern;
timingPattern.baseBpm = pattern_.baseBpm;
timingPattern.patternOffsetMilliseconds = pattern_.patternOffsetMilliseconds;
timingPattern.timing = std::move(timing);
// Only the final source position is needed to bound the measure cache.
if (!noteTree_.empty())
    timingPattern.notes.push_back({noteTree_.rbegin()->second.note.position});
auto built = MusicalTimeline::TryCreate(timingPattern, runtimeOffset_);
if (auto *rejection = std::get_if<TimelineRejection>(&built))
    return std::move(rejection->error);
auto &timeline = std::get<MusicalTimeline>(built);
const auto &effects = Effects();
if (auto error = CheckDocument(timingPattern, effects, timeline))
    return error;
// Effects() lists effectTree_'s commands in its order, so begins[i] belongs to the tree's i-th command.
const auto begins = CompiledBegins(effects.commands, timeline);
auto scroll = ScrollAutomation::TryCreate(timeline.CompileEffects(effects, begins));
if (auto *error = std::get_if<EditError>(&scroll))
    return std::move(*error);
decltype(timingTree_) timingTree;
for (const auto &directive : timingPattern.timing)
    timingTree.emplace(directive.position, directive);
decltype(effectIndex_) effectsByTime;
std::size_t begin = 0;
for (const auto &[position, command] : effectTree_)
{
    if (timeline.IsEffectActive(command))
        effectsByTime.insert_or_assign({command.Type(), begins[begin]}, &command);
    ++begin;
}

struct NoteUpdate
{
    CompiledPatternNote *note;
    RhythmTime time;
    double speed;
    bool active;
};
std::vector<NoteUpdate> updates;
updates.reserve(noteTree_.size());
decltype(timeIndex_) times;
decltype(noteSpeedIndex_) speedIndex;
for (auto &[key, note] : noteTree_)
{
    if (auto error = CheckNote(note.note, effects, timeline))
        return error;
    // The new timeline saw only the last note; every note's N/D must compute exactly with the new timing.
    if (auto error = timeline.CheckPosition(note.note.position))
        return error;
    const auto time = timeline.Compile(note.note.position);
    const auto speed = IndexedNoteSpeed(effectsByTime, timeline, note.note.position, time);
    if (const auto *error = std::get_if<EditError>(&speed))
        return *error;
    times.emplace(TimeKey{time, key.second}, &note);
    speedIndex.emplace(std::get<double>(speed), key.second);
    updates.push_back({&note, time, std::get<double>(speed), timeline.IsPositionActive(note.note.position)});
}

HistoryState before, after;
before.timing = Timing();
after.timing = timingPattern.timing;
auto history = PrepareHistory(std::move(before), std::move(after));
// Publication performs no allocation; failed preparation leaves the edit untouched.
timingTree_.swap(timingTree);
timeIndex_.swap(times);
noteSpeedIndex_.swap(speedIndex);
effectIndex_.swap(effectsByTime);
timeline_ = std::move(timeline);
scroll_ = std::move(std::get<ScrollAutomation>(scroll));
minimumScrollMultiplier_ = MinimumEndpointSpeed(effectTree_, timeline_);
for (const auto &update : updates)
{
    update.note->timing = update.time;
    update.note->scrollMultiplier = update.speed;
    update.note->positionActive = update.active;
}
timingDirty_ = notesDirty_ = dirty_ = true;
++revision_;
CommitHistory(history);
return std::nullopt;
}

namespace
{
// The YMM as its file will read back, or why it would not: an audio path that leaves the Music folder (a song folder
// keeps its audio there, FMT-01.8), or a value that would not stay one value (a line break, a comma in a tag).
std::variant<MusicDocument, EditError> ReadBackMusic(const MusicDocument &music)
{
const auto &audio = music.audioFile;
const bool rooted = audio.has_root_name() || audio.has_root_directory();
const auto parent = [](const std::filesystem::path &part) { return part.native() == L".."; };
const bool climbs = std::ranges::any_of(audio, parent);
if (rooted || climbs)
    return EditError{"The audio file must be inside the song's Music folder."};
// A role is part of its line's key, which ends at the first colon.
const auto colon = [](const std::string &role) { return role.find(':') != std::string::npos; };
if (std::ranges::any_of(music.artistRoles, colon))
    return EditError{"An artist's role must not contain a colon."};
auto parsed = ChartParser{}.ParseMusic(ChartEditor::WriteMusic(music));
const bool sameNotations = parsed.document.names.size() == music.names.size() &&
                           parsed.document.artists.size() == music.artists.size();
const bool sameTags = parsed.document.tags.size() == music.tags.size();
if (!parsed.diagnostics.empty() || !sameNotations || !sameTags)
    return EditError{"Song text must not contain line breaks, and a tag must not contain a comma."};
return std::move(parsed.document);
}
} // namespace

void ChartEditor::OpenMusic(MusicDocument music)
{
savedMusic_ = music;
music_ = std::move(music);
++revision_;
}

std::optional<EditError> ChartEditor::ReplaceMusic(MusicDocument music)
{
if (!music_)
    return EditError{"This chart has no song file (YMM) to edit."};
auto readBack = ReadBackMusic(music);
if (auto *error = std::get_if<EditError>(&readBack))
    return std::move(*error);
// The editor keeps what the file will read back, so a later save and the catalog agree with the screen.
auto &stored = std::get<MusicDocument>(readBack);
stored.sourcePath = music_->sourcePath;
if (stored == *music_)
    return std::nullopt;
HistoryState before, after;
before.music = *music_;
after.music = stored;
auto history = PrepareHistory(std::move(before), std::move(after));
RestoreMusic(std::move(stored));
CommitHistory(history);
return std::nullopt;
}

std::optional<EditError> ChartEditor::ReplaceEffects(EffectDocument effects)
{
if (auto error = CheckEffects(effects))
    return error;
HistoryState before, after;
before.effects = Effects();
after.effects = effects;
auto history = PrepareHistory(std::move(before), std::move(after));
if (auto error = SwapEffects(std::move(effects)))
    return error;
CommitHistory(history);
return std::nullopt;
}

std::optional<EditError> ChartEditor::CheckEffects(EffectDocument &effects) const
{
if (auto error = TryResolveEffectInterpolations(effects))
    return error;
if (effects.sourcePath.empty())
    effects.sourcePath = effects_.sourcePath;
return CheckDocument(Pattern(), effects, timeline_);
}

std::optional<EditError> ChartEditor::SwapEffects(EffectDocument effects)
{
const auto begins = CompiledBegins(effects.commands, timeline_);
auto scroll = ScrollAutomation::TryCreate(timeline_.CompileEffects(effects, begins));
if (auto *error = std::get_if<EditError>(&scroll))
    return std::move(*error);
decltype(effectTree_) commands;
decltype(effectIndex_) index;
decltype(soundChangeTree_) changes;
for (std::size_t i = 0; i < effects.commands.size(); ++i)
{
    const auto entry = commands.emplace(effects.commands[i].position, std::move(effects.commands[i]));
    if (timeline_.IsEffectActive(entry->second))
        index.insert_or_assign({entry->second.Type(), begins[i]}, &entry->second);
}
for (auto &change : effects.hitSoundChanges)
    changes.emplace(change.position, std::move(change));
// The notes whose compiled speed changes, with the new speed.
std::vector<std::pair<CompiledPatternNote *, double>> speeds;
for (auto &[key, note] : noteTree_)
{
    const auto speed = IndexedNoteSpeed(index, timeline_, key.first, note.timing);
    if (const auto *error = std::get_if<EditError>(&speed))
        return *error;
    if (std::get<double>(speed) != note.scrollMultiplier)
        speeds.emplace_back(&note, std::get<double>(speed));
}
const bool sourcesChanged = effects.sourcePath != effects_.sourcePath || effects.hitSounds != effects_.hitSounds;

// Swap the owning trees with their lookup index as one transaction. std::map
// node addresses survive swap, so no pointers reference the old command tree.
effectTree_.swap(commands);
effectIndex_.swap(index);
soundChangeTree_.swap(changes);
// A changed speed moves its node within the speed index: extracting and inserting a node allocates nothing.
for (const auto &[note, speed] : speeds)
{
    auto node = noteSpeedIndex_.extract({note->scrollMultiplier, note->note.sourceOrder});
    if (node.empty())
        FailContract("Every note has its speed in the speed index.");
    node.value().first = speed;
    noteSpeedIndex_.insert(std::move(node));
}
effects_.sourcePath.swap(effects.sourcePath);
effects_.hitSounds.swap(effects.hitSounds);
effects_.interpolations.swap(effects.interpolations);
effects_.commands.clear();
effects_.hitSoundChanges.clear();
scroll_ = std::move(std::get<ScrollAutomation>(scroll));
minimumScrollMultiplier_ = MinimumEndpointSpeed(effectTree_, timeline_);
for (const auto &[note, speed] : speeds)
    note->scrollMultiplier = speed;
effectsDirty_ = dirty_ = true;
notesDirty_ = notesDirty_ || !speeds.empty();
audioSourceRevision_ += sourcesChanged;
++revision_;
return std::nullopt;
}

std::optional<EditError> ChartEditor::AddNote(MusicalPosition position, int keyType,
                                              std::optional<MusicalPosition> end, std::vector<std::string> extra,
                                              std::span<const std::size_t> replaced)
{
if (end && *end <= position)
    return EditError{"Long note end must follow its start."};
if (nextNoteId_ > std::numeric_limits<std::size_t>::max() - 2)
    FailContract("Note ID space exhausted.");
auto compiledHead = CompileNote({position, keyType, end ? 1 : 0, {}, std::move(extra), {}, nextNoteId_});
if (auto *error = std::get_if<EditError>(&compiledHead))
    return std::move(*error);
auto &head = std::get<CompiledPatternNote>(compiledHead);
std::optional<CompiledPatternNote> tail;
if (end)
{
    auto compiledTail = CompileNote({*end, keyType, 2, {}, {}, {}, nextNoteId_ + 1});
    if (auto *error = std::get_if<EditError>(&compiledTail))
        return std::move(*error);
    tail = std::move(std::get<CompiledPatternNote>(compiledTail));
}
const auto replacedIds = ReplacedNoteIds(replaced);
if (const auto *stale = std::get_if<EditError>(&replacedIds))
    return *stale;
const auto &removed = std::get<std::vector<std::size_t>>(replacedIds);
HistoryState before, after;
for (const auto id : removed)
    before.notes.push_back(noteTree_.at(noteKeys_.at(id)).note);
after.notes.push_back(head.note);
if (tail)
    after.notes.push_back(tail->note);
auto history = PrepareHistory(std::move(before), std::move(after));
std::vector<CompiledPatternNote> changed{std::move(head)};
if (tail)
    changed.push_back(std::move(*tail));
ApplyNotePatch(removed, changed);
nextNoteId_ += end ? 2 : 1;
CommitHistory(history);
return std::nullopt;
}

std::variant<std::vector<std::size_t>, EditError> ChartEditor::ReplacedNoteIds(
    std::span<const std::size_t> replaced) const
{
// Validate every ID before the edit starts; a long-note endpoint takes its partner along.
std::set<std::size_t> ids;
for (const auto id : replaced)
{
    if (!noteKeys_.contains(id))
        return EditError{"Replaced note no longer exists."};
    ids.insert(id);
    if (const auto partner = longPartners_.find(id); partner != longPartners_.end())
        ids.insert(partner->second);
}
return std::vector<std::size_t>(ids.begin(), ids.end());
}

void ChartEditor::EraseNote(std::size_t id) noexcept
{
const auto key = noteKeys_.find(id);
if (key == noteKeys_.end())
    return;
const auto note = noteTree_.find(key->second);
if (note != noteTree_.end())
{
    timeIndex_.erase({note->second.timing, id});
    noteSpeedIndex_.erase({note->second.scrollMultiplier, id});
    tailCount_ -= note->second.note.actionType == LongNoteTailAction;
    noteTree_.erase(note);
}
longEndpoints_.erase(key->second);
noteKeys_.erase(key);
longPartners_.erase(id);
}

void ChartEditor::ApplyNotePatch(std::span<const std::size_t> removed, std::span<const CompiledPatternNote> changed)
{
decltype(noteTree_) notes;
decltype(noteKeys_) keys;
decltype(timeIndex_) times;
decltype(noteSpeedIndex_) speeds;
decltype(longEndpoints_) endpoints;
bool affectsPairs = false;
EditorNotePatch patch{revision_ + 1, {}, {changed.begin(), changed.end()}};
for (auto id : removed)
    if (const auto old = noteKeys_.find(id); old != noteKeys_.end())
    {
        patch.removed.push_back(noteTree_.at(old->second));
        affectsPairs |= patch.removed.back().note.actionType != 0;
    }
std::size_t addedTails = 0;
for (const auto &note : changed)
{
    const auto id = note.note.sourceOrder;
    const NoteKey key{note.note.position, id};
    notes.emplace(key, note);
    keys.emplace(id, key);
    // The note it borrows is set once the note is in noteTree_ below.
    times.emplace(TimeKey{note.timing, id}, nullptr);
    speeds.emplace(note.scrollMultiplier, id);
    addedTails += note.note.actionType == LongNoteTailAction;
    if (note.note.actionType != 0)
    {
        endpoints.emplace(key, id);
        affectsPairs = true;
    }
}
auto pairs = affectsPairs ? BuildLongPartners(removed, changed) : decltype(longPartners_){};
// Addition, property edits, deletion and history replay share one atomic
// tree/index publication. Allocate only for changed events before this point.
for (auto id : removed)
    EraseNote(id);
noteTree_.merge(notes);
noteKeys_.merge(keys);
timeIndex_.merge(times);
for (const auto &note : changed)
{
    const auto id = note.note.sourceOrder;
    timeIndex_.at({note.timing, id}) = &noteTree_.at({note.note.position, id});
}
noteSpeedIndex_.merge(speeds);
longEndpoints_.merge(endpoints);
if (affectsPairs)
    longPartners_.swap(pairs);
tailCount_ += addedTails;
lastNotePatch_ = std::move(patch);
InvalidateNoteSnapshots();
}

std::optional<EditorNoteSelection> ChartEditor::FindNote(std::size_t id) const
{
if (!noteKeys_.contains(id))
    return {};
auto note = noteTree_.at(noteKeys_.at(id));
if (note.note.actionType == 2)
{
    const auto partner = longPartners_.find(id);
    if (partner == longPartners_.end())
        return {};
    id = partner->second;
    note = noteTree_.at(noteKeys_.at(id));
}
EditorNoteSelection result{std::move(note), {}};
if (const auto partner = longPartners_.find(id); partner != longPartners_.end())
    result.tail = noteTree_.at(noteKeys_.at(partner->second));
return result;
}

std::optional<EditError> ChartEditor::UpdateNote(std::size_t id, PatternNote head, std::optional<MusicalPosition> end)
{
const auto selected = FindNote(id);
if (!selected)
    return EditError{"Selected note no longer exists."};
id = selected->head.note.sourceOrder;
head.sourceOrder = id;
head.source = selected->head.note.source;
head.actionType = end ? 1 : 0;
if (auto error = CheckNote(head, Effects(), timeline_))
    return error;
auto compiledHead = CompileNote(std::move(head));
if (auto *error = std::get_if<EditError>(&compiledHead))
    return std::move(*error);
std::vector<CompiledPatternNote> changed{std::move(std::get<CompiledPatternNote>(compiledHead))};
std::optional<std::size_t> oldTail;
if (selected->tail)
    oldTail = selected->tail->note.sourceOrder;
const bool needsId = end && !oldTail;
if (needsId && nextNoteId_ == std::numeric_limits<std::size_t>::max())
    FailContract("Note ID space exhausted.");
if (end)
{
    auto tail = selected->tail ? selected->tail->note : PatternNote{};
    tail.position = *end;
    tail.keyType = changed.front().note.keyType;
    tail.actionType = 2;
    tail.sourceOrder = oldTail.value_or(nextNoteId_);
    if (auto error = CheckNote(tail, Effects(), timeline_))
        return error;
    auto compiledTail = CompileNote(std::move(tail));
    if (auto *error = std::get_if<EditError>(&compiledTail))
        return std::move(*error);
    changed.push_back(std::move(std::get<CompiledPatternNote>(compiledTail)));
    if (*end <= changed.front().note.position)
        return EditError{"Long note end must follow its start in musical position."};
}
const std::array excluded{id, oldTail.value_or(id)};
HistoryState before, after;
before.notes.push_back(selected->head.note);
if (selected->tail)
    before.notes.push_back(selected->tail->note);
for (const auto &note : changed)
    after.notes.push_back(note.note);
auto history = PrepareHistory(std::move(before), std::move(after));
ApplyNotePatch(excluded, changed);
nextNoteId_ += needsId;
CommitHistory(history);
return std::nullopt;
}

void ChartEditor::DeleteNote(std::size_t sourceOrder)
{
if (!noteKeys_.contains(sourceOrder))
    return;
std::optional<std::size_t> partner;
if (const auto pair = longPartners_.find(sourceOrder); pair != longPartners_.end())
    partner = pair->second;
const std::array excluded{sourceOrder, partner.value_or(sourceOrder)};
HistoryState before;
before.notes.push_back(noteTree_.at(noteKeys_.at(sourceOrder)).note);
if (partner)
    before.notes.push_back(noteTree_.at(noteKeys_.at(*partner)).note);
auto history = PrepareHistory(std::move(before), {});
ApplyNotePatch(excluded, {});
CommitHistory(history);
}

std::optional<EditError> ChartEditor::SetMeasureLength(std::int64_t measure, Rational length,
                                                       const std::optional<std::size_t> replacedTiming)
{
if (measure < 0 || measure >= MaximumMeasureCount || length <= Rational{})
    return EditError{"Invalid measure length."};
auto pattern = Pattern();
if (replacedTiming && *replacedTiming < pattern.timing.size())
    pattern.timing.erase(pattern.timing.begin() + static_cast<std::ptrdiff_t>(*replacedTiming));
std::erase_if(pattern.timing, [measure](const TimingDirective &d) {
    return d.type == TimingDirectiveType::MeasureLength && d.position.measure == measure;
});
pattern.timing.push_back({{measure, {}}, TimingDirectiveType::MeasureLength, 0, length});
const auto built = MusicalTimeline::TryCreate(pattern, runtimeOffset_);
if (const auto *rejection = std::get_if<TimelineRejection>(&built))
    return rejection->error;
const auto &changed = std::get<MusicalTimeline>(built);
for (auto &note : pattern.notes)
{
    if (note.position.fraction >= changed.MeasureLength(note.position.measure))
        note.position = changed.PositionAtWholeNotes(changed.PositionToWholeNotes(note.position));
}
// Carry endpoints independently, but never silently save a reversed or
// zero-length pair. Keep the original document when the edit is invalid.
std::map<std::size_t, MusicalPosition> moved;
for (const auto &note : pattern.notes)
    if (longPartners_.contains(note.sourceOrder))
        moved.emplace(note.sourceOrder, note.position);
for (const auto &[id, partner] : longPartners_)
{
    const bool head = EndpointOf(noteTree_.at(noteKeys_.at(id)).note) == LongNoteEndpoint::Head;
    if (head && moved.at(partner) <= moved.at(id))
        return EditError{"Measure change would reverse/collapse a long note. Move its endpoints first."};
}
return Replace(std::move(pattern), Effects());
}

std::string ChartEditor::WritePattern(const PatternDocument &pattern)
{
std::ostringstream out;
out.imbue(std::locale::classic());
out << "Version: " << YmpFormatVersion << "\n[Metadata]\n"
    << "Effect file: " << utf8::GenericPathToUtf8Lossy(pattern.effectFile) << '\n'
    << "BG: " << utf8::GenericPathToUtf8Lossy(pattern.backgroundFile) << '\n'
    << "offset: " << Shortest{pattern.backgroundOffsetX} << ", " << Shortest{pattern.backgroundOffsetY} << '\n'
    // A romanized line stands right below the text it romanizes, written even when empty so it can be filled in.
    << "Pattern Name: " << pattern.name << '\n'
    << "Romanized Pattern Name: " << pattern.romanizedName << '\n';
// The first maker's romanized line has no number, like the one line of files from before each maker had one.
if (pattern.makers.empty())
    out << "Romanized Pattern Maker: \n";
for (std::size_t i = 0; i < pattern.makers.size(); ++i)
{
    const std::string number = std::to_string(i + 1);
    out << "Pattern Maker " << number << ": " << pattern.makers[i].name << '\n'
        << "Romanized Pattern Maker" << (i == 0 ? "" : " " + number) << ": " << pattern.makers[i].romanized << '\n';
}
// An empty Tags line reads back as one empty tag, so a chart without tags has no Tags line (as in WriteMusic).
if (!pattern.tags.empty())
{
    out << "Tags: ";
    for (std::size_t i = 0; i < pattern.tags.size(); ++i)
        out << (i ? ", " : "") << pattern.tags[i];
    out << '\n';
}
out << "Pattern Offset: " << Shortest{pattern.patternOffsetMilliseconds};
// Written only when the chart has one: a missing line is a preview from the beginning.
if (pattern.previewMilliseconds)
    out << "\nPreview Time: " << *pattern.previewMilliseconds;
out << "\nBase BPM: " << Shortest{pattern.baseBpm}
    << "\n[Difficulty]\nMode: " << pattern.mode << "\nJudgeLevel: " << pattern.judgementLevel.Format() << '\n';
out << "[Time Signature]\n";
auto timing = pattern.timing;
std::ranges::stable_sort(timing, {}, &TimingDirective::position);
std::int64_t measure = 0;
for (const auto &d : timing)
{
    Advance(out, measure, d.position.measure);
    if (d.type == TimingDirectiveType::MeasureLength)
        out << "#measure " << Fraction(d.ratio) << '\n';
    else
        out << Fraction(d.position.fraction) << ", " << (d.type == TimingDirectiveType::Bpm ? "#bpm " : "#delay ")
            << Shortest{d.value} << '\n';
}
out << "[Pattern]\n";
measure = 0;
auto notes = pattern.notes;
std::ranges::stable_sort(notes, {}, &PatternNote::position);
for (const auto &n : notes)
{
    Advance(out, measure, n.position.measure, pattern.systemBreakMeasures);
    out << Fraction(n.position.fraction) << ", " << n.keyType << ", " << n.actionType << ", " << n.hitSound;
    for (const auto &extra : n.extraData)
        out << ", " << extra;
    out << '\n';
}
if (!pattern.systemBreakMeasures.empty())
    Advance(out, measure, *std::ranges::max_element(pattern.systemBreakMeasures), pattern.systemBreakMeasures);
return out.str();
}

std::string ChartEditor::WriteEffects(const EffectDocument &effects)
{
std::ostringstream out;
out.imbue(std::locale::classic());
out << "Version: " << YmeFormatVersion << "\n[Interpolation]\n";
for (const auto &[name, expression] : effects.interpolations) out << name << ": " << expression << '\n';
out << "[HitSounds]\n";
for (const auto &[index, path] : effects.hitSounds) out << index << ": " << utf8::GenericPathToUtf8Lossy(path) << '\n';
auto commands = effects.commands;
std::ranges::stable_sort(commands, {}, &EffectCommand::position);
for (const auto group : {"Speed", "Sounds", "Zone"})
{
    out << '[' << group << "]\n";
    for (const auto &c : commands)
    {
        if (EffectSection(c.Type()) != group) continue;
        WriteEffect(out, c);
    }
    if (std::string_view(group) == "Sounds")
        for (const auto &c : effects.hitSoundChanges)
        {
            WritePosition(out, c.position);
            out << ", #HitSound " << (c.keyType == 1 ? "Don" : "Kat") << ' ' << c.soundIndex << '\n';
        }
}
return out.str();
}

std::string ChartEditor::WriteMusic(const MusicDocument &music)
{
std::ostringstream out;
out.imbue(std::locale::classic());
out << "Version: " << YmmFormatVersion << '\n' << "File: " << utf8::GenericPathToUtf8Lossy(music.audioFile) << '\n';
// Each notation on its own key line; the romanized line right below the first one, written even when empty so it can
// be filled in, as the converter writes it.
const auto notations = [&out](const std::string_view key, const std::vector<std::string> &values,
                              const std::span<const std::string> roles, const std::string &romanized) {
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        const std::string_view role = index < roles.size() ? std::string_view(roles[index]) : std::string_view{};
        const bool numbered = std::ranges::all_of(role, [](const char c) { return c >= '0' && c <= '9'; });
        out << key << ' ';
        if (numbered)
            out << index + 1;
        else
            out << role;
        out << ": " << values[index] << '\n';
        if (index == 0)
            out << "Romanized " << key << ": " << romanized << '\n';
    }
    if (values.empty())
        out << "Romanized " << key << ": " << romanized << '\n';
};
notations("Music Name", music.names, {}, music.romanizedName);
notations("Artist", music.artists, music.artistRoles, music.romanizedArtist);
// An empty Tags line reads back as one empty tag, so a song without tags keeps no Tags line.
if (music.tags.empty())
    return out.str();
out << "Tags: ";
for (std::size_t index = 0; index < music.tags.size(); ++index)
    out << (index == 0 ? "" : ",") << music.tags[index];
out << '\n';
return out.str();
}

namespace
{
// One file of a save: where it goes, its staged copy, the backup kept until every file is installed, its text, and
// whether the save writes it.
struct SaveFile
{
    std::filesystem::path target, temp, backup;
    std::string text;
    bool writes{};
};

SaveFile PlanSaveFile(std::filesystem::path target, std::string text, const bool writes)
{
SaveFile file{std::move(target), {}, {}, std::move(text), writes};
file.temp = file.target;
file.temp += L".editor.tmp";
file.backup = file.target;
file.backup += L".editor.bak";
return file;
}

// No two files of one save, staged copies and backups included, may be one file.
std::optional<EditError> CheckSaveFiles(std::span<const SaveFile> files)
{
std::vector<std::filesystem::path> all;
for (const auto &file : files)
    all.insert(all.end(), {file.target, file.temp, file.backup});
return CheckSavePaths(all);
}

// Whether a text the save writes reads back as the same document. Text the user typed (a name with a line break) may
// not, so this is checked before any file is touched.
template <class Document>
bool ReadsBack(const std::string &text, const ParseResult<Document> &parsed, std::string (*const write)(const Document &))
{
return parsed.Succeeded() && write(parsed.document) == text;
}

// Stages and installs every file. Dropped before Commit, it undoes what it did: removes the installed files,
// puts the backups back and deletes the staged copies, in that order.
class SaveTransaction final
{
  public:
    explicit SaveTransaction(std::span<const SaveFile> files) : files_(files), backed_(files.size()),
                                                                installed_(files.size())
    {
    }
    ~SaveTransaction()
    {
        if (!committed_)
            RollBack();
    }
    SaveTransaction(const SaveTransaction &) = delete;
    SaveTransaction &operator=(const SaveTransaction &) = delete;

    // A file the user has open elsewhere, a full disk or a read-only folder stops the save; the destructor then
    // undoes what was done.
    [[nodiscard]] std::optional<EditError> Stage() const
    {
        for (const auto &file : files_)
            if (!WriteFile(file.temp, file.text))
                return EditError{"Could not write the staged chart files."};
        return std::nullopt;
    }
    [[nodiscard]] std::optional<EditError> Install()
    {
        for (std::size_t index = 0; index < files_.size(); ++index)
        {
            bool backed = false;
            auto error = MoveAside(files_[index].target, files_[index].backup, backed);
            backed_[index] = backed;
            if (error)
                return error;
        }
        for (std::size_t index = 0; index < files_.size(); ++index)
        {
            if (auto error = Move(files_[index].temp, files_[index].target))
                return error;
            installed_[index] = true;
        }
        return std::nullopt;
    }
    // Every file is in place: the backups are no longer needed.
    void Commit() noexcept
    {
        committed_ = true;
        std::error_code ignored;
        for (std::size_t index = 0; index < files_.size(); ++index)
            if (backed_[index])
                std::filesystem::remove(files_[index].backup, ignored);
    }

  private:
    [[nodiscard]] static std::optional<EditError> Move(const std::filesystem::path &from,
                                                       const std::filesystem::path &to)
    {
        if (const auto error = MoveFileOver(from, to))
            return EditError{"Could not replace the chart files: " + error.message()};
        return std::nullopt;
    }
    // Keeps an existing file as its backup; a file that does not exist yet has none.
    [[nodiscard]] static std::optional<EditError> MoveAside(const std::filesystem::path &file,
                                                            const std::filesystem::path &backup, bool &backed)
    {
        std::error_code error;
        if (!std::filesystem::exists(file, error))
            return error ? std::optional{EditError{"Could not replace the chart files: " + error.message()}}
                         : std::nullopt;
        if (auto failure = Move(file, backup))
            return failure;
        backed = true;
        return std::nullopt;
    }
    void RollBack() const noexcept
    {
        std::error_code ignored;
        for (std::size_t index = 0; index < files_.size(); ++index)
            if (installed_[index])
                std::filesystem::remove(files_[index].target, ignored);
        for (std::size_t index = 0; index < files_.size(); ++index)
            if (backed_[index])
                static_cast<void>(MoveFileOver(files_[index].backup, files_[index].target));
        for (const auto &file : files_)
            std::filesystem::remove(file.temp, ignored);
    }

    // style-allow(reference-member): one call of Save, whose files outlive the transaction
    std::span<const SaveFile> files_;
    // Per file: moved aside to its backup, and installed. Sized once before any file is touched.
    std::vector<bool> backed_, installed_;
    bool committed_{};
};

// Recovery files left by an interrupted save are reported, not overwritten. A file or folder that cannot be written
// is reported too, after the transaction has undone what it did.
std::optional<EditError> InstallFiles(std::span<const SaveFile> files)
{
std::error_code error;
for (const auto &file : files)
{
    if (!file.target.parent_path().empty())
        std::filesystem::create_directories(file.target.parent_path(), error);
    if (error)
        return EditError{"Could not create the chart folder: " + error.message()};
}
// Stage every file first and retain recoverable backups if any replace
// fails. Existing backups are never overwritten. A path that cannot be checked counts as present.
for (const auto &file : files)
    for (const auto &path : {file.temp, file.backup})
    {
        const bool present = std::filesystem::exists(path, error);
        if (present || error)
            return EditError{"Editor recovery files exist; recover/remove them before saving."};
    }
SaveTransaction transaction(files);
// Staging can fail after creating any temporary file. It belongs to
// the same rollback boundary as installing the completed files.
if (auto failure = transaction.Stage())
    return failure;
if (auto failure = transaction.Install())
    return failure;
transaction.Commit();
return std::nullopt;
}
// The YME name of a chart that names none: the YMP's own name, then "name (2)", "name (3)"... A file that is already
// there belongs to someone else (the YMP does not name it), so it is never taken. Why no name could be checked, when
// the folder cannot be read.
std::variant<std::filesystem::path, EditError> FreeEffectFile(const std::filesystem::path &patternPath)
{
const std::wstring stem = patternPath.stem().wstring();
for (int copy = 1;; ++copy)
{
    std::filesystem::path name = copy == 1 ? stem + L".yme" : stem + L" (" + std::to_wstring(copy) + L").yme";
    std::error_code error;
    const bool exists = std::filesystem::exists(patternPath.parent_path() / name, error);
    if (error)
        return EditError{"Could not check the chart folder: " + error.message()};
    if (!exists)
        return name;
}
}
} // namespace

ChartEditor::ChartFiles ChartEditor::FilesOf(const PatternDocument &pattern) const
{
const auto effects = pattern.effectFile.empty()
                         ? std::filesystem::path{}
                         : (pattern.sourcePath.parent_path() / pattern.effectFile).lexically_normal();
return {{pattern.sourcePath, WritePattern(pattern)}, {effects, WriteEffects(Effects())}};
}

std::variant<bool, EditError> ChartEditor::Writes(const ChartFile &file, const ChartFile &saved)
{
if (file != saved)
    return true;
// A YME without a name has no file to be missing.
if (file.path.empty())
    return false;
std::error_code error;
const bool exists = std::filesystem::exists(file.path, error);
if (error)
    return EditError{"Could not check the chart folder: " + error.message()};
return !exists;
}

std::variant<ChartEditor::SavePlan, EditError> ChartEditor::PlanSave() const
{
SavePlan plan{Pattern()};
plan.files = FilesOf(plan.pattern);
auto writesPattern = Writes(plan.files.pattern, savedFiles_.pattern);
auto writesEffects = Writes(plan.files.effects, savedFiles_.effects);
for (auto *const checked : {&writesPattern, &writesEffects})
    if (auto *const error = std::get_if<EditError>(checked))
        return std::move(*error);
plan.writesPattern = std::get<bool>(writesPattern);
plan.writesEffects = std::get<bool>(writesEffects);
const bool writesChart = plan.writesPattern || plan.writesEffects;
if (writesChart && plan.pattern.effectFile.empty())
{
    auto name = FreeEffectFile(pattern_.sourcePath);
    if (auto *error = std::get_if<EditError>(&name))
        return std::move(*error);
    plan.pattern.effectFile = std::get<std::filesystem::path>(std::move(name));
    plan.files = FilesOf(plan.pattern);
    plan.writesPattern = plan.writesEffects = true;
}
return plan;
}

std::optional<std::string> ChartEditor::SavedChartVersion() const
{
if (pattern_.sourcePath.empty())
    return std::nullopt;
const auto planned = PlanSave();
const auto *const plan = std::get_if<SavePlan>(&planned);
if (plan == nullptr || (!plan->writesPattern && !plan->writesEffects))
    return std::nullopt;
const auto hash = [](const ChartFile &file, const bool writes) {
    return writes ? ChartBytesHash(file.text) : TryChartFileHash(file.path);
};
const auto patternHash = hash(plan->files.pattern, plan->writesPattern);
const auto effectHash = hash(plan->files.effects, plan->writesEffects);
if (!patternHash || !effectHash)
    return std::nullopt;
return ChartVersionOf(*patternHash, *effectHash);
}

void ChartEditor::MarkSaved() noexcept
{
dirty_ = false;
savedHistoryState_ = historyState_;
}

std::optional<EditError> ChartEditor::Save()
{
if (pattern_.sourcePath.empty())
    return EditError{"No YMP save path."};
auto planned = PlanSave();
if (auto *error = std::get_if<EditError>(&planned))
    return std::move(*error);
auto plan = std::get<SavePlan>(std::move(planned));
const bool writesMusic = music_.has_value() && music_ != savedMusic_;
const auto &[pattern, effects] = plan.files;
std::vector<SaveFile> files;
files.push_back(PlanSaveFile(pattern.path, pattern.text, plan.writesPattern));
if (!effects.path.empty())
    files.push_back(PlanSaveFile(effects.path, effects.text, plan.writesEffects));
if (writesMusic)
    files.push_back(PlanSaveFile(music_->sourcePath, WriteMusic(*music_), true));
if (std::ranges::none_of(files, &SaveFile::writes))
{
    MarkSaved();
    return std::nullopt;
}
// The files left alone are checked too: a written one must not be one of them under another name.
if (auto error = CheckSaveFiles(files))
    return error;
const ChartParser parser;
const bool patternReads = !plan.writesPattern || ReadsBack(pattern.text, parser.ParsePattern(pattern.text), &WritePattern);
const bool effectsRead = !plan.writesEffects || ReadsBack(effects.text, parser.ParseEffect(effects.text), &WriteEffects);
if (!patternReads || !effectsRead)
    return EditError{"Serialized chart failed validation; originals were not modified."};
if (writesMusic && !ReadsBack(files.back().text, parser.ParseMusic(files.back().text), &WriteMusic))
    return EditError{"Serialized song file failed validation; originals were not modified."};
std::erase_if(files, [](const SaveFile &file) { return !file.writes; });
auto historyPaths = PrepareSavedHistoryPaths(plan.pattern.effectFile);
auto effectPath = effects.path.empty() ? effects_.sourcePath : effects.path;
auto savedMusic = music_;
if (auto error = InstallFiles(files))
    return error;
// Publication cannot allocate after the on-disk transaction has committed.
pattern_.effectFile.swap(plan.pattern.effectFile);
effects_.sourcePath.swap(effectPath);
for (auto &[target, value] : historyPaths)
    target->swap(value);
savedMusic_.swap(savedMusic);
std::swap(savedFiles_, plan.files);
MarkSaved();
return std::nullopt;
}

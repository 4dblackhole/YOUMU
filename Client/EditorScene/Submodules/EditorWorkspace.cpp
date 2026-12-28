#include "EditorWorkspace.h"
#include "Contract/ContractFailure.h"
#include "App/AssetPaths.h"
#include "GameLog/GameLog.h"
#include "Records/PlayRecordStore.h"
#include "Catalog/SongLayout.h"
#include "EditorFieldEdit.h"
#include "EditorTime.h"
#include "EditorValueParsing.h"
#include "EditorSupport.h"
#include "Presentation/DisplayText.h"
#include "Utf8/Utf8.h"
#include "EditorTimingKinds.h"
#include "Modes/EditorModeFactory.h"

namespace
{
    // The timing with `directive` written at its position, replacing the one of its type there.
    std::vector<TimingDirective> Written(std::vector<TimingDirective> timing, const TimingDirective &directive)
    {
        std::erase_if(timing, [&directive](const auto &d) {
            return d.position == directive.position && d.type == directive.type;
        });
        timing.push_back(directive);
        return timing;
    }
    // The document an open or a new draft gave, or why there is none.
    std::optional<EditorMessage> Take(EditorDocumentOpen opened, std::unique_ptr<IEditorDocument> &document)
    {
        if (auto *const reason = std::get_if<std::string>(&opened))
            return EditorMessage::Literal(std::move(*reason));
        document = std::get<std::unique_ptr<IEditorDocument>>(std::move(opened));
        return std::nullopt;
    }
} // namespace

void EditorWorkspace::Initialize()
{
    if (!mode_)
        mode_ = CreateEditorMode(request_.mode);
    // Song select enters the editor only with a chart its mode opened (EditorDocumentLoader) or a new difficulty of
    // a supported mode, so a workspace with no mode or no document here is a bug.
    if (!mode_)
        FailContract("The editor requires a supported mode.");
    std::optional<EditorMessage> failed;
    if (!editor_ && request_.editorNewDifficulty)
    {
        failed = Take(mode_->NewDocument(request_), editor_);
        creating_ = true;
        tab_ = EditorTab::Metadata;
    }
    else if (!editor_)
        failed = Take(mode_->OpenDocument(request_), editor_);
    if (failed)
        FailContract("The editor requires a chart its mode opened or a new difficulty.");
    audioSourceRevision_ = editor_->AudioSourceRevision();
}
void EditorWorkspace::UpdateAnalysis()
{
    // A failure replaces the status text as it is (its number goes up); the rebuild it requests shows it.
    const auto source = analysis_.Update(Document(), *mode_, *skin_, request_);
    if (source.error)
    {
        status_ = *source.error;
        revisions_.Raise(EditorChange::Status);
    }
    const auto spectrum = analysis_.PollSpectrum();
    if (spectrum.error)
    {
        status_ = *spectrum.error;
        revisions_.Raise(EditorChange::Status);
    }
    if (spectrum.changed || source.changed)
        RequestRebuild();
}
void EditorWorkspace::ReportAutomationError()
{
    const auto error = displayValues_.Error(Document());
    if (error.empty() || error == reportedAutomationError_)
        return;
    reportedAutomationError_ = error;
    SetStatus(EditorMessage::Literal(reportedAutomationError_));
}
void EditorWorkspace::DocumentChanged()
{
    timingRows_ = {};
    effectRows_ = {};
    std::erase_if(selectedNotes_, [this](auto id) { return !Document().FindNote(id); });
    // Resolved path comparison prevents unnecessary worker restarts. Marker
    // invalidation follows document identity/revision, regardless of active tab.
    if (audioSourceRevision_ != Document().AudioSourceRevision())
    {
        audioSourceRevision_ = Document().AudioSourceRevision();
        analysis_.Invalidate();
    }
    Changed(EditorChange::Document);
    // Rows of the edited lists are no longer selected.
    Changed(EditorChange::Selection);
}
void EditorWorkspace::UpdatePlayback()
{
    if (!playback_.Active())
        return;
    if (auto failed = PrepareAudioPreview())
    {
        playback_.Pause();
        Changed(EditorChange::Transport);
        SetStatus(std::move(*failed));
        return;
    }
    const auto musicLength = playback_.MusicDuration();
    playback_.Update(metronome_.Files(), analysis_.FilesRevision(), metronome_.Cues(), metronome_.CueRevision(),
                     ChartEnd());
    // The music's length is known once playback opened it: the timeline may reach further.
    if (playback_.MusicDuration() != musicLength)
        Changed(EditorChange::Timeline);
    // Playing stopped at the end.
    if (!playback_.Active())
        Changed(EditorChange::Transport);
    const auto time = playback_.Position();
    timeMs_ = time.count() / 1000.0;
    if (!playback_.Active() ||
        std::abs(static_cast<long double>(time.count()) - lastPlaybackPresentation_.count()) >=
            16'667.0 * playback_.Rate())
    {
        lastPlaybackPresentation_ = time;
        Changed(EditorChange::Time);
    }
    // An error that stopped playback is shown before the music warning, which it would otherwise cover.
    const auto &warning = playback_.MusicWarning();
    if (const auto &error = playback_.Error())
    {
        shownMusicWarning_ = warning;
        if (status_ != *error)
            SetStatus(*error);
    }
    else if (warning != shownMusicWarning_)
    {
        // Shown once when the music is let go; playback goes on with the hit sounds.
        shownMusicWarning_ = warning;
        if (warning)
            SetStatus(*warning);
    }
}
std::optional<EditorMessage> EditorWorkspace::PrepareAudioPreview()
{
    if (auto failed = analysis_.CacheAudioMarkers(Document(), DocumentKey(), *mode_))
        return failed;
    constexpr double ShortestMetronomeSeconds = 8.0;
    const double end = std::max(ChartEnd().count() / 1'000'000.0,
                                analysis_.MusicDurationSeconds().value_or(ShortestMetronomeSeconds));
    return EditorMessage::From(metronome_.Prepare(*skin_, Document(), DocumentKey(), end, analysis_.Files(),
                                                  analysis_.FilesRevision(), analysis_.Markers()));
}
std::optional<EditorMessage> EditorWorkspace::SetPatternOffset(double milliseconds)
{
    if (!TryMicroseconds(milliseconds))
        return EditorMessage::Keyed(EditorTimeOutOfClock);
    auto pattern = Document().Pattern();
    pattern.patternOffsetMilliseconds = milliseconds;
    return Replace(std::move(pattern), Document().Effects());
}

EditorAction PatternOffsetStep(const double milliseconds)
{
    return [milliseconds](const EditorActionContext &context) {
        const double now = context.state.Document().Header().PatternOffsetMilliseconds();
        context.state.ReportRefusal(context.state.SetPatternOffset(now + milliseconds));
    };
}

EditorFieldCommit PatternOffsetCommit()
{
    return NumberCommit([](EditorWorkspace &state, const double milliseconds) { return state.SetPatternOffset(milliseconds); });
}
std::optional<EditorMessage> EditorWorkspace::TogglePlayback()
{
    const auto musicLength = playback_.MusicDuration();
    if (auto failed = playback_.Toggle())
        return std::move(*failed);
    if (playback_.MusicDuration() != musicLength)
        Changed(EditorChange::Timeline);
    timeMs_ = playback_.Position().count() / 1000.0;
    nextZToZero_ = false;
    nextXToMusicEnd_ = false;
    Changed(EditorChange::Transport);
    Changed(EditorChange::Time);
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::SetPlaybackRate(double rate)
{
    if (auto failed = playback_.SetRate(rate))
        return std::move(*failed);
    timeMs_ = playback_.Position().count() / 1000.0;
    Changed(EditorChange::Transport);
    Changed(EditorChange::Time);
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::SeekFirstNote()
{
    const bool zero = nextZToZero_;
    // Zero, or the first note; a chart without notes also seeks zero.
    const auto notes = zero ? std::nullopt : Document().NoteTimeRange();
    if (auto refused = Seek(notes ? notes->first.count() / 1000.0 : 0))
        return refused;
    nextZToZero_ = !zero;
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::SeekLastNote()
{
    const bool musicEnd = nextXToMusicEnd_;
    const auto notes = Document().NoteTimeRange();
    double milliseconds = notes ? notes->second.count() / 1000.0 : 0;
    if (musicEnd)
    {
        const auto duration = analysis_.MusicDurationSeconds();
        if (HasMusic() && !duration)
            return EditorMessage::Keyed("Editor.errors.musicDurationNotReady");
        milliseconds = HasMusic() ? *duration * 1000.0 : ChartEnd().count() / 1000.0;
    }
    if (auto refused = Seek(milliseconds))
        return refused;
    nextXToMusicEnd_ = !musicEnd;
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::SetRealtimeZoom(const double factor)
{
    if (!std::isfinite(factor) || factor < EditorScoreState::MinimumRealtimeZoom ||
        factor > EditorScoreState::MaximumRealtimeZoom)
        return EditorMessage::Keyed("Editor.errors.realtimeZoomRange");
    score_.realtimeZoom = factor;
    Changed(EditorChange::Score);
    return std::nullopt;
}
std::variant<bool, EditError> EditorWorkspace::HasSystemBreakAtCursor() const
{
    auto measure = MeasureNearTime(Document().Timeline(), timeMs_);
    if (auto *const refused = std::get_if<EditError>(&measure))
        return std::move(*refused);
    return std::ranges::binary_search(Document().Header().SystemBreakMeasures(), std::get<std::int64_t>(measure));
}
std::optional<EditorMessage> EditorWorkspace::ToggleSystemBreak()
{
    std::int64_t measure{};
    if (auto refused = Assign(measure, MeasureNearTime(Document().Timeline(), timeMs_)))
        return refused;
    if (measure <= 0)
        return EditorMessage::Keyed("Editor.errors.firstMeasureRow");
    auto pattern = Document().Pattern();
    auto &breaks = pattern.systemBreakMeasures;
    const auto found = std::ranges::lower_bound(breaks, measure);
    if (found != breaks.end() && *found == measure)
        breaks.erase(found);
    else
        breaks.insert(found, measure);
    // One edit: Undo restores the previous rows.
    return Replace(std::move(pattern), Document().Effects());
}
bool EditorWorkspace::ReportRefusal(std::optional<EditorMessage> refused)
{
    if (!refused)
        return false;
    SetStatus(std::move(*refused));
    return true;
}
std::optional<EditorMessage> EditorWorkspace::CheckReach(const double baseBpm, const double offsetMilliseconds,
                                                         std::vector<TimingDirective> timing) const
{
    PatternDocument tempo;
    tempo.baseBpm = baseBpm;
    tempo.patternOffsetMilliseconds = offsetMilliseconds;
    tempo.timing = std::move(timing);
    const auto built =
        MusicalTimeline::TryCreate(tempo, RhythmDuration{std::int64_t{request_.globalOffsetMs} * 1'000});
    const auto *const next = std::get_if<MusicalTimeline>(&built);
    if (next == nullptr) // The document refuses it with its own reason.
        return std::nullopt;
    const auto beyond = [](const MusicalTimeline &timeline, const double milliseconds) {
        const auto found = FindMeasureNearTime(timeline, milliseconds);
        const auto *const none = std::get_if<std::string_view>(&found);
        return none != nullptr && *none == EditorTimeBeyondMeasures;
    };
    // A chart that is already so (a long music file) can still be edited, also back into reach.
    for (const auto held : {std::optional{timeMs_}, MusicEndMilliseconds()})
        if (held && beyond(*next, *held) && !beyond(Document().Timeline(), *held))
            return EditorMessage::Keyed(EditorTimeBeyondMeasures);
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::Replace(PatternDocument pattern, EffectDocument effects)
{
    if (auto refused = CheckReach(pattern.baseBpm, pattern.patternOffsetMilliseconds, pattern.timing))
        return refused;
    if (auto refused = editor_->Replace(std::move(pattern), std::move(effects)))
        return EditorMessage::From(*refused);
    DocumentChanged();
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::ReplaceHeader(PatternDocument header)
{
    if (auto refused = editor_->ReplaceHeader(std::move(header)))
        return EditorMessage::From(*refused);
    DocumentChanged();
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::ReplaceMusic(MusicDocument music)
{
    if (auto refused = editor_->ReplaceMusic(std::move(music)))
        return EditorMessage::From(*refused);
    DocumentChanged();
    return std::nullopt;
}
std::optional<EditorWorkspace::BlockRefusal> EditorWorkspace::ReplaceNotes(PatternDocument pattern)
{
    if (auto refused = mode_->FindRefusedNote(Document(), pattern))
        return *refused;
    return Replace(std::move(pattern), Document().Effects());
}
std::optional<EditorMessage> EditorWorkspace::AddNote(MusicalPosition position, int keyType,
                                                      std::optional<MusicalPosition> end,
                                                      std::vector<std::string> extra,
                                                      std::span<const std::size_t> replaced)
{
    if (auto refused = editor_->AddNote(position, keyType, end, std::move(extra), replaced))
        return EditorMessage::From(*refused);
    DocumentChanged();
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::UpdateNote(std::size_t id, PatternNote note,
                                                         std::optional<MusicalPosition> end)
{
    if (auto refused = editor_->UpdateNote(id, std::move(note), end))
        return EditorMessage::From(*refused);
    DocumentChanged();
    return std::nullopt;
}
void EditorWorkspace::DeleteNote(std::size_t order)
{
    editor_->DeleteNote(order);
    DocumentChanged();
}
std::optional<EditorMessage> EditorWorkspace::SetMeasureLength(const std::int64_t measure, const Rational length,
                                                               const std::optional<std::size_t> replacedRow)
{
    auto timing = Document().Timing();
    if (replacedRow)
        timing.erase(timing.begin() + static_cast<std::ptrdiff_t>(*replacedRow));
    timing = Written(std::move(timing), {{measure, {}}, TimingDirectiveType::MeasureLength, 0, length});
    if (auto refused = CheckReach(std::move(timing)))
        return refused;
    if (auto refused = editor_->SetMeasureLength(measure, length, replacedRow))
        return EditorMessage::From(*refused);
    DocumentChanged();
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::Seek(double milliseconds)
{
    // Check before publishing; preserve grid seeking beyond music and negative pre-roll.
    const auto measure = FindMeasureNearTime(Document().Timeline(), milliseconds);
    if (const auto *refused = std::get_if<std::string_view>(&measure))
        return EditorMessage::Keyed(*refused);
    if (const auto *refused = std::get_if<EditError>(&measure))
        return EditorMessage::From(*refused);
    if (auto failed = playback_.Seek(Microseconds(milliseconds)))
        return std::move(*failed);
    timeMs_ = milliseconds;
    ++seeks_;
    nextZToZero_ = false;
    nextXToMusicEnd_ = false;
    Changed(EditorChange::Time);
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::SetFirstMeasure(std::int64_t measure)
{
    if (measure < 0 || measure >= MaximumMeasureCount)
        return EditorMessage::Keyed("Editor.errors.firstMeasureRange");
    score_.firstMeasure = measure;
    Changed(EditorChange::Score);
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::SetDivision(std::int64_t division)
{
    if (auto refused = EditorScoreState::CheckDivision(division))
        return std::move(*refused);
    score_.division = static_cast<int>(division);
    Changed(EditorChange::Score);
    return std::nullopt;
}
void EditorWorkspace::ShowView(const ComposeView view)
{
    score_.Show(view);
    Changed(EditorChange::Layout);
}
void EditorWorkspace::SelectTab(EditorTab value)
{
    if (creating_ && !OpensWhileCreating(value))
        return;
    tab_ = value;
    listOffset_ = 0;
    mode_->EndSelectionDrag();
    Changed(EditorChange::Layout);
    Changed(EditorChange::Mode);
}
void EditorWorkspace::OpenPanel(EditorPanel panel)
{
    const bool row = panel != EditorPanel::Notes;
    // Another row starts with nothing of its list selected, from its top.
    if (row && row_ != panel)
    {
        listOffset_ = 0;
        timingRows_ = {};
        effectRows_ = {};
        Changed(EditorChange::Selection);
    }
    if (row)
        row_ = panel;
    panel_ = panel;
    tab_ = EditorTab::Compose;
    mode_->EndSelectionDrag();
    Changed(EditorChange::Layout);
    Changed(EditorChange::Mode);
}
namespace
{
    // Option.ini's rows and the Compose rows are the same rows in the same default order.
    static_assert(EditorEffectRowNames.size() == editor_layout::EffectRows.size());
    EditorPanel PanelOf(const EditorEffectRow row) noexcept
    {
        return editor_layout::EffectRows[static_cast<std::size_t>(row)];
    }
    EditorEffectRow EffectRowOf(const EditorPanel panel) noexcept
    {
        const auto found = std::ranges::find(editor_layout::EffectRows, panel);
        return static_cast<EditorEffectRow>(found - editor_layout::EffectRows.begin());
    }
} // namespace

void EditorWorkspace::SetRowOrder(const EditorRowOrder &order)
{
    if (rowOrder_ == order)
        return;
    rowOrder_ = order;
    Changed(EditorChange::Layout);
}

EditorPanel EditorWorkspace::RowAt(const std::size_t index) const noexcept
{
    const auto &rows = rowOrder_.FromTop();
    return PanelOf(rows[std::min(index, rows.size() - 1)]);
}

std::size_t EditorWorkspace::RowIndex(const EditorPanel row) const noexcept
{
    const auto &rows = rowOrder_.FromTop();
    return static_cast<std::size_t>(std::ranges::find(rows, EffectRowOf(row)) - rows.begin());
}

bool EditorWorkspace::MoveRow(const EditorPanel row, const std::size_t index)
{
    auto rows = rowOrder_.FromTop();
    const std::size_t from = RowIndex(row), to = std::min(index, rows.size() - 1);
    if (from >= rows.size() || from == to)
        return false;
    if (from < to)
        std::rotate(rows.begin() + static_cast<std::ptrdiff_t>(from), rows.begin() + static_cast<std::ptrdiff_t>(from) + 1,
                    rows.begin() + static_cast<std::ptrdiff_t>(to) + 1);
    else
        std::rotate(rows.begin() + static_cast<std::ptrdiff_t>(to), rows.begin() + static_cast<std::ptrdiff_t>(from),
                    rows.begin() + static_cast<std::ptrdiff_t>(from) + 1);
    SetRowOrder(EditorRowOrder(rows));
    return true;
}

void EditorWorkspace::ChooseRow(const EditorPanel row)
{
    if (Focus() != EditorFocus::Notes)
    {
        OpenPanel(row);
        return;
    }
    if (row_ == row)
        return;
    row_ = row;
    listOffset_ = 0;
    tab_ = EditorTab::Compose;
    Changed(EditorChange::Layout);
}
void EditorWorkspace::ClosePanel()
{
    panel_.reset();
    Changed(EditorChange::Layout);
}
void EditorWorkspace::SelectTimingPosition(MusicalPosition p)
{
    EditTimingForm([p](auto &form) {
        form.measure = std::to_string(p.measure + 1);
        form.fraction = Fraction(p.fraction);
    });
    OpenPanel(EditorPanel::Timing);
}
std::optional<EditorMessage> EditorWorkspace::ReplaceTiming(std::vector<TimingDirective> timing)
{
    if (auto refused = CheckReach(timing))
        return refused;
    if (auto refused = editor_->ReplaceTiming(std::move(timing)))
        return EditorMessage::From(*refused);
    DocumentChanged();
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::RemoveTiming(std::size_t row)
{
    auto timing = Document().Timing();
    if (row >= timing.size())
        return EditorMessage::Keyed("Editor.errors.timingRowGone");
    timing.erase(timing.begin() + row);
    return ReplaceTiming(std::move(timing));
}
std::optional<EditorMessage> EditorWorkspace::WriteTiming(const TimingDirective &directive,
                                                          std::optional<std::size_t> replacedRow)
{
    auto timing = Document().Timing();
    if (replacedRow)
        timing.erase(timing.begin() + static_cast<std::ptrdiff_t>(*replacedRow));
    return ReplaceTiming(Written(std::move(timing), directive));
}
std::optional<EditorMessage> EditorWorkspace::ApplyBpm()
{
    return TimingKind(EditorTimingKind::Bpm).Add(*this);
}
std::optional<EditorMessage> EditorWorkspace::ApplyMeasureLength(const std::optional<std::size_t> replacedRow)
{
    const auto at = ParsePosition(timingForm_.measure, "0/1");
    if (const auto *refused = std::get_if<EditorMessage>(&at))
        return *refused;
    const auto length = ParsePosition("1", timingForm_.measureLength);
    if (const auto *refused = std::get_if<EditorMessage>(&length))
        return *refused;
    return SetMeasureLength(std::get<MusicalPosition>(at).measure, std::get<MusicalPosition>(length).fraction,
                            replacedRow);
}
std::optional<EditorMessage> EditorWorkspace::AddTiming()
{
    return TimingKind(timingForm_.kind).Add(*this);
}
std::optional<EditorMessage> EditorWorkspace::ApplyTimingRow()
{
    const auto row = ListAnchor();
    if (!row)
        return AddTiming();
    if (*row >= Document().Timing().size())
        return EditorMessage::Keyed("Editor.errors.timingRowGone");
    return TimingKind(timingForm_.kind).ReplaceRow(*this, *row);
}
std::optional<EditorMessage> EditorWorkspace::RemoveEffect(std::size_t row)
{
    auto effects = Document().Effects();
    if (row < effects.commands.size())
        effects.commands.erase(effects.commands.begin() + row);
    else
    {
        row -= effects.commands.size();
        if (row >= effects.hitSoundChanges.size())
            return EditorMessage::Keyed("Editor.errors.effectRowGone");
        effects.hitSoundChanges.erase(effects.hitSoundChanges.begin() + row);
    }
    return ReplaceEffects(std::move(effects));
}
std::optional<EditorMessage> EditorWorkspace::ReplaceEffects(EffectDocument effects)
{
    if (auto refused = editor_->ReplaceEffects(std::move(effects)))
        return EditorMessage::From(*refused);
    DocumentChanged();
    return std::nullopt;
}
std::optional<EditorMessage> EditorWorkspace::WriteDraftedEffects(std::variant<EffectDocument, EditorMessage> drafted)
{
    if (auto *refused = std::get_if<EditorMessage>(&drafted))
        return std::move(*refused);
    return ReplaceEffects(std::get<EffectDocument>(std::move(drafted)));
}
std::optional<EditorMessage> EditorWorkspace::ApplyEffect()
{
    return WriteDraftedEffects(effectForm_.Apply(Document().Effects()));
}
std::optional<EditorMessage> EditorWorkspace::ApplyEffectRow()
{
    const auto row = ListAnchor();
    if (!row)
        return ApplyEffect();
    auto effects = Document().Effects();
    if (*row < effects.commands.size())
        effects.commands.erase(effects.commands.begin() + static_cast<std::ptrdiff_t>(*row));
    else if (*row - effects.commands.size() < effects.hitSoundChanges.size())
        effects.hitSoundChanges.erase(effects.hitSoundChanges.begin() +
                                      static_cast<std::ptrdiff_t>(*row - effects.commands.size()));
    else
        return EditorMessage::Keyed("Editor.errors.effectRowGone");
    return WriteDraftedEffects(effectForm_.Apply(effects));
}
bool EditorWorkspace::HasMusic() const
{
    // A Music file that does not open or decode is like none (FMT-01): the chart ends by its notes.
    if (!analysis_.Files().contains("Music") || analysis_.MusicUnreadable())
        return false;
    // Only a warning about the current files counts: new files are read again.
    return !playback_.DroppedMusicOf(analysis_.FilesRevision());
}
// Where the chart itself ends: the last note. Without a background sound the measure after the last note's is the end,
// so that the notes are not cut off at it (user decision 12-03). A next measure whose line is off the clock (a very
// slow tempo) counts as none, as past the last measure.
RhythmTime EditorWorkspace::ChartEnd() const
{
    const auto notes = Document().NoteTimeRange();
    const auto last = notes ? notes->second : RhythmTime{};
    if (HasMusic())
        return last;
    const auto &timeline = Document().Timeline();
    const auto measure = FindMeasureNearTime(timeline, last.count() / 1000.0);
    const auto *found = std::get_if<std::int64_t>(&measure);
    if (found == nullptr || *found + 1 >= MaximumMeasureCount)
        return last;
    const MusicalPosition next{*found + 1, {}};
    return timeline.CheckPosition(next) ? last : std::max(last, timeline.Compile(next));
}
std::pair<double, double> EditorWorkspace::TimelineRangeMilliseconds() const
{
    double begin = 0, end = 1;
    if (const auto notes = Document().NoteTimeRange())
        begin = std::min(begin, notes->first.count() / 1000.0);
    end = std::max(end, ChartEnd().count() / 1000.0);
    return {begin, std::max(end, MusicEndMilliseconds().value_or(end))};
}
std::optional<double> EditorWorkspace::MusicEndMilliseconds() const
{
    std::optional<double> end;
    // Music that playback let go no longer sets the length (HasMusic), though its analysis read it.
    const auto music = analysis_.Data().sounds.find("Music");
    if (HasMusic() && music != analysis_.Data().sounds.end())
        end = music->second.durationSeconds * 1000.0;
    if (const auto duration = playback_.MusicDuration())
        end = std::max(end.value_or(0), duration->count() / 1000.0);
    return end;
}
void EditorWorkspace::SelectTool(int value)
{
    mode_->SelectTool(value);
    Changed(EditorChange::Mode);
}
std::size_t EditorWorkspace::RecordsDeletedBySave() const
{
    if (creating_ || !recordDatabase_ || !editor_)
        return 0;
    auto version = editor_->SavedChartVersion();
    if (!version)
        return 0;
    const ChartSighting saving{Document().SourcePath(), std::move(*version)};
    const auto counted = PlayRecordStore(*recordDatabase_).CountDeletedBy(saving);
    if (const auto *problem = std::get_if<std::string>(&counted))
    {
        game_log::Write("record versions: " + *problem);
        return 0;
    }
    return std::get<std::size_t>(counted);
}
std::optional<EditorWorkspace::SaveRefusal> EditorWorkspace::Save()
{
    bool write = true;
    if (creating_)
    {
        // Create writes the pair, then the editor continues on the files it wrote.
        auto hitSounds = Document().Effects().hitSounds;
        auto music = Document().Music();
        auto created = mode_->CreateDocument(Document(), request_);
        if (auto *failure = std::get_if<CreationFailure>(&created))
            return SaveRefusal{std::move(*failure)};
        auto opened = std::get<GameplayLaunchRequest>(std::move(created));
        std::unique_ptr<IEditorDocument> document;
        if (auto failed = Take(mode_->OpenDocument(opened), document))
            return SaveRefusal{std::move(*failed)};
        request_ = std::move(opened);
        HoldDocument(std::move(document));
        creating_ = false;
        // The locked tabs and the menu's Create open up.
        Changed(EditorChange::Layout);
        // Create takes only the metadata; a hit sound table typed before it is saved into the new YME.
        write = !hitSounds.empty();
        if (write)
        {
            auto effects = Document().Effects();
            effects.hitSounds = std::move(hitSounds);
            if (auto refused = editor_->Replace(Document().Pattern(), std::move(effects)))
                return SaveRefusal{EditorMessage::From(*refused)};
        }
        // Song values changed before Create are saved into the song's YMM with the new pair.
        const auto &openedMusic = Document().Music();
        if (music && openedMusic && *music != *openedMusic)
        {
            if (auto refused = editor_->ReplaceMusic(std::move(*music)))
                return SaveRefusal{EditorMessage::From(*refused)};
            write = true;
        }
        DocumentChanged();
    }
    // The version the save gives the chart: none when it leaves the YMP and the YME as they are, whose records then stay
    // as they are too.
    auto version = write && recordDatabase_ ? editor_->SavedChartVersion() : std::nullopt;
    if (write)
        if (auto refused = editor_->Save())
            return SaveRefusal{EditorMessage::From(*refused)};
    // A chart that names no YME yet has none to open.
    if (!Document().Pattern().effectFile.empty())
        request_.effectPath = Document().Effects().sourcePath;
    // The records follow the files just written; a failure only waits for the next scan to apply it.
    if (version)
    {
        const ChartSighting saved{Document().SourcePath(), std::move(*version)};
        if (auto problem = PlayRecordStore(*recordDatabase_).UpdateChartVersions({&saved, 1}))
            game_log::Write("record versions: " + *problem);
    }
    // The last error goes, and the saved document shows as no longer changed.
    SetStatus({});
    ++saves_;
    // The files just written may be the song's YMM or name another BG.
    chartFiles_.Invalidate();
    Changed(EditorChange::Document);
    return std::nullopt;
}
void EditorWorkspace::HoldDocument(std::unique_ptr<IEditorDocument> document)
{
    editor_ = std::move(document);
    ++documentGeneration_;
    // The memory follows the Revision number alone, which a new document may share with the old one.
    displayValues_ = EditorDisplayValues{};
    reportedAutomationError_.clear();
    audioSourceRevision_ = editor_->AudioSourceRevision();
    analysis_.Invalidate();
    chartFiles_.Invalidate();
}
std::optional<EditorMessage> EditorWorkspace::Reload()
{
    chartFiles_.Invalidate();
    RequestRebuild();
    if (creating_)
        return std::nullopt;
    std::unique_ptr<IEditorDocument> document;
    if (auto failed = Take(mode_->OpenDocument(request_), document))
        return failed;
    HoldDocument(std::move(document));
    // The notes and rows the selection named belong to the document that went.
    selectedNotes_.clear();
    noteSelectionRange_.reset();
    DocumentChanged();
    return std::nullopt;
}
const EditorChartFiles &EditorWorkspace::ChartFiles()
{
    const auto look = [this](EditorChartFiles &files) { files = LookForChartFiles(); };
    if (chartFiles_.Get(look).backgroundName != Document().Header().BackgroundFile())
        chartFiles_.Invalidate();
    return chartFiles_.Get(look);
}
EditorChartFiles EditorWorkspace::LookForChartFiles() const
{
    // The chart's BG for Preview and the Metadata thumbnail, from the song folder's BG folder.
    EditorChartFiles files{Document().Header().BackgroundFile(), {}, {}, MusicMetadataPath()};
    std::error_code error;
    auto path = SongLayout::BackgroundPath(request_.SongFolder(), files.backgroundName);
    if (!path || !std::filesystem::is_regular_file(*path, error))
        return files;
    const auto written = std::filesystem::last_write_time(*path, error);
    files.backgroundWritten = error ? std::nullopt : std::optional{written};
    files.background = std::move(path);
    return files;
}
std::optional<EditorMessage> EditorWorkspace::PlaceNote(MusicalPosition position)
{
    return mode_->PlaceNote(*this, position);
}

std::wstring EditorWorkspace::SongTitle() const
{
    const auto &music = Document().Music();
    if (!music)
        return request_.songTitle.empty() ? Document().SourcePath().stem().wstring() : request_.songTitle;
    const auto title = NotationText(music->names, music->romanizedName, notation_);
    return title.empty() ? music->sourcePath.stem().wstring() : utf8::ToWideLossy(title);
}
std::wstring EditorWorkspace::SongArtist() const
{
    const auto &music = Document().Music();
    if (!music)
        return request_.songArtist;
    const auto artist = NotationText(music->artists, music->romanizedArtist, notation_);
    return artist.empty() ? std::wstring(display_text::NoValue) : utf8::ToWideLossy(artist);
}
void EditorWorkspace::SetNotation(const TextNotation notation)
{
    if (std::exchange(notation_, notation) != notation)
        Changed(EditorChange::Document);
}
std::optional<std::filesystem::path> EditorWorkspace::MusicMetadataPath() const
{
    const auto folder = request_.SongFolder();
    if (!folder)
        return std::nullopt;
    auto metadata = SongLayout::FindMusicMetadata(*folder);
    auto *const path = std::get_if<std::filesystem::path>(&metadata);
    return path != nullptr ? std::optional{std::move(*path)} : std::nullopt;
}

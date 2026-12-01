#include "EditorWorkspace.h"
#include "App/AssetPaths.h"
#include "Catalog/SongLayout.h"
#include "EditorTime.h"
#include "EditorValueParsing.h"
#include "EditorSupport.h"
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
} // namespace

void EditorWorkspace::Initialize()
{
    if (!mode_)
        mode_ = CreateEditorMode(request_.mode);
    if (!editor_ && request_.editorNewDifficulty)
    {
        editor_ = mode_->NewDocument(request_);
        creating_ = true;
        tab_ = EditorTab::Metadata;
    }
    if (!editor_)
        editor_ = mode_->OpenDocument(request_);
    if (!editor_)
        throw std::runtime_error("Editor mode did not provide a document.");
    audioSourceRevision_ = editor_->AudioSourceRevision();
}
void EditorWorkspace::UpdateAnalysis()
{
    const bool sourceChanged = analysis_.Update(Document(), *mode_, skin_, request_, status_);
    if (analysis_.PollSpectrum(status_) || sourceChanged)
        RequestRebuild();
}
void EditorWorkspace::DocumentChanged()
{
    selectedTiming_.clear();
    selectedEffects_.clear();
    timingSelectionAnchor_.reset();
    effectSelectionAnchor_.reset();
    std::erase_if(selectedNotes_, [this](auto id) { return !Document().FindNote(id); });
    // Resolved path comparison prevents unnecessary worker restarts. Marker
    // invalidation follows document identity/revision, regardless of active tab.
    if (audioSourceRevision_ != Document().AudioSourceRevision())
    {
        audioSourceRevision_ = Document().AudioSourceRevision();
        analysis_.Invalidate();
    }
    RequestRebuild();
}
void EditorWorkspace::UpdatePlayback()
{
    if (!playback_.Active())
        return;
    try
    {
        PrepareAudioPreview();
    }
    catch (const std::exception &error)
    {
        playback_.Pause();
        SetStatus(error.what());
        return;
    }
    playback_.Update(metronome_.Files(), analysis_.FilesRevision(), metronome_.Cues(), metronome_.CueRevision(),
                     Document().NoteTimeRange().second);
    const auto time = playback_.Position();
    timeMs_ = time.count() / 1000.0;
    if (!playback_.Active() ||
        std::abs(static_cast<long double>(time.count()) - lastPlaybackPresentation_.count()) >=
            16'667.0 * playback_.Rate())
    {
        lastPlaybackPresentation_ = time;
        RequestRebuild();
    }
    if (!playback_.Error().empty() && status_ != playback_.Error())
        SetStatus(playback_.Error());
}
void EditorWorkspace::PrepareAudioPreview()
{
    analysis_.CacheAudioMarkers(Document(), *mode_);
    const double end = std::max(Document().NoteTimeRange().second.count() / 1'000'000.0,
                                analysis_.MusicDurationSeconds().value_or(8.0));
    metronome_.Prepare(skin_, Document(), end, analysis_.Files(), analysis_.FilesRevision(), analysis_.Markers());
}
void EditorWorkspace::SetPatternOffset(double milliseconds)
{
    static_cast<void>(Microseconds(milliseconds));
    auto pattern = Document().Pattern();
    pattern.patternOffsetMilliseconds = milliseconds;
    Replace(std::move(pattern), Document().Effects());
}
void EditorWorkspace::TogglePlayback()
{
    playback_.Toggle();
    timeMs_ = playback_.Position().count() / 1000.0;
    nextZToZero_ = false;
    nextXToMusicEnd_ = false;
    RequestRebuild();
}
void EditorWorkspace::SetPlaybackRate(double rate)
{
    playback_.SetRate(rate);
    timeMs_ = playback_.Position().count() / 1000.0;
    RequestRebuild();
}
void EditorWorkspace::SeekFirstNote()
{
    const bool zero = nextZToZero_;
    Seek(zero ? 0 : Document().NoteTimeRange().first.count() / 1000.0);
    nextZToZero_ = !zero;
}
void EditorWorkspace::SeekLastNote()
{
    const bool musicEnd = nextXToMusicEnd_;
    double milliseconds = Document().NoteTimeRange().second.count() / 1000.0;
    if (musicEnd)
    {
        const auto duration = analysis_.MusicDurationSeconds();
        if (!duration)
            throw std::runtime_error("Music duration is not ready. Wait for audio analysis and press X again.");
        milliseconds = *duration * 1000.0;
    }
    Seek(milliseconds);
    nextXToMusicEnd_ = !musicEnd;
}
void EditorWorkspace::SetRealtimeZoom(const double factor)
{
    if (!std::isfinite(factor) || factor < EditorScoreState::MinimumRealtimeZoom ||
        factor > EditorScoreState::MaximumRealtimeZoom)
        throw std::invalid_argument("Realtime zoom must be within 0.25..4.");
    score_.realtimeZoom = factor;
    RequestRebuild();
}
bool EditorWorkspace::HasSystemBreakAtCursor() const
{
    const auto measure = MeasureNearTime(Document().Timeline(), timeMs_);
    return std::ranges::binary_search(Document().Pattern().systemBreakMeasures, measure);
}
void EditorWorkspace::ToggleSystemBreak()
{
    const auto measure = MeasureNearTime(Document().Timeline(), timeMs_);
    if (measure <= 0)
        throw std::invalid_argument("The first measure always starts a score row.");
    auto pattern = Document().Pattern();
    auto &breaks = pattern.systemBreakMeasures;
    const auto found = std::ranges::lower_bound(breaks, measure);
    if (found != breaks.end() && *found == measure)
        breaks.erase(found);
    else
        breaks.insert(found, measure);
    // One edit: Undo restores the previous rows.
    Replace(std::move(pattern), Document().Effects());
}
void EditorWorkspace::Replace(PatternDocument pattern, EffectDocument effects)
{
    ThrowIfRejected(editor_->Replace(std::move(pattern), std::move(effects)));
    DocumentChanged();
}
void EditorWorkspace::AddNote(MusicalPosition position, int keyType, std::optional<MusicalPosition> end,
                              std::vector<std::string> extra, std::span<const std::size_t> replaced)
{
    ThrowIfRejected(editor_->AddNote(position, keyType, end, std::move(extra), replaced));
    DocumentChanged();
}
void EditorWorkspace::UpdateNote(std::size_t id, PatternNote note, std::optional<MusicalPosition> end)
{
    ThrowIfRejected(editor_->UpdateNote(id, std::move(note), end));
    DocumentChanged();
}
void EditorWorkspace::DeleteNote(std::size_t order)
{
    editor_->DeleteNote(order);
    DocumentChanged();
}
void EditorWorkspace::SetMeasureLength(std::int64_t measure, Rational length)
{
    ThrowIfRejected(editor_->SetMeasureLength(measure, length));
    DocumentChanged();
}
void EditorWorkspace::Seek(double milliseconds)
{
    // Validate before publishing; preserve grid seeking beyond music and negative pre-roll.
    static_cast<void>(MeasureNearTime(Document().Timeline(), milliseconds));
    playback_.Seek(Microseconds(milliseconds));
    timeMs_ = milliseconds;
    nextZToZero_ = false;
    nextXToMusicEnd_ = false;
    RequestRebuild();
}
void EditorWorkspace::SetFirstMeasure(std::int64_t measure)
{
    if (measure < 0 || measure >= MaximumMeasureCount)
        throw std::invalid_argument("First measure must be in 0..99,999.");
    score_.firstMeasure = measure;
    RequestRebuild();
}
void EditorWorkspace::SetDivision(std::int64_t division)
{
    if (auto refused = EditorScoreState::CheckDivision(division))
        throw std::invalid_argument(*refused);
    score_.division = static_cast<int>(division);
    RequestRebuild();
}
void EditorWorkspace::SetRealtime(bool realtime)
{
    score_.Show(realtime ? ComposeView::Realtime : ComposeView::Score);
    RequestRebuild();
}
void EditorWorkspace::SetPreview()
{
    score_.Show(ComposeView::Preview);
    mode_->CancelInteraction();
    RequestRebuild();
}
void EditorWorkspace::SelectTab(EditorTab value)
{
    if (creating_ && !OpensWhileCreating(value))
        return;
    tab_ = value;
    listOffset = 0;
    mode_->CloseToolMenu();
    RequestRebuild();
}
void EditorWorkspace::OpenPanel(EditorPanel panel)
{
    if (panel_ != panel)
        listOffset = 0;
    panel_ = panel;
    tab_ = EditorTab::Compose;
    mode_->CloseToolMenu();
    RequestRebuild();
}
void EditorWorkspace::ClosePanel()
{
    panel_.reset();
    listOffset = 0;
    RequestRebuild();
}
void EditorWorkspace::SelectTimingPosition(MusicalPosition p)
{
    timingForm.measure = std::to_string(p.measure + 1);
    timingForm.fraction = Fraction(p.fraction);
    OpenPanel(EditorPanel::Timing);
}
void EditorWorkspace::RemoveTiming(std::size_t row)
{
    auto timing = Document().Timing();
    if (row >= timing.size())
        throw std::out_of_range("Timing row no longer exists.");
    timing.erase(timing.begin() + row);
    ThrowIfRejected(editor_->ReplaceTiming(std::move(timing)));
    DocumentChanged();
}
void EditorWorkspace::ApplyBpm()
{
    const auto directive = *TimingKind(EditorTimingKind::Bpm).Directive(timingForm);
    ThrowIfRejected(editor_->ReplaceTiming(Written(Document().Timing(), directive)));
    DocumentChanged();
}
void EditorWorkspace::ApplyMeasureLength()
{
    SetMeasureLength(Position(timingForm.measure, "0/1").measure, Position("1", timingForm.measureLength).fraction);
}
void EditorWorkspace::ApplyDelay()
{
    const auto directive = *TimingKind(EditorTimingKind::Delay).Directive(timingForm);
    ThrowIfRejected(editor_->ReplaceTiming(Written(Document().Timing(), directive)));
    DocumentChanged();
}
void EditorWorkspace::AddTiming()
{
    TimingKind(timingForm.kind).Add(*this);
}
void EditorWorkspace::ApplyTimingRow()
{
    const auto row = ListAnchor();
    if (!row)
    {
        AddTiming();
        return;
    }
    const auto &timing = Document().Timing();
    if (*row >= timing.size())
        throw std::out_of_range("Timing row no longer exists.");
    // A measure length keeps its carry rules; other kinds replace the row in one edit.
    const auto directive = TimingKind(timingForm.kind).Directive(timingForm);
    if (!directive)
    {
        const bool sameMeasure = timing[*row].type == TimingDirectiveType::MeasureLength &&
                                 timing[*row].position.measure == Position(timingForm.measure, "0/1").measure;
        if (!sameMeasure)
            RemoveTiming(*row);
        ApplyMeasureLength();
        return;
    }
    auto replaced = timing;
    replaced.erase(replaced.begin() + static_cast<std::ptrdiff_t>(*row));
    ThrowIfRejected(editor_->ReplaceTiming(Written(std::move(replaced), *directive)));
    DocumentChanged();
}
void EditorWorkspace::RemoveEffect(std::size_t row)
{
    auto effects = Document().Effects();
    if (row < effects.commands.size())
        effects.commands.erase(effects.commands.begin() + row);
    else
    {
        row -= effects.commands.size();
        if (row >= effects.hitSoundChanges.size())
            throw std::out_of_range("Effect row no longer exists.");
        effects.hitSoundChanges.erase(effects.hitSoundChanges.begin() + row);
    }
    ThrowIfRejected(editor_->ReplaceEffects(std::move(effects)));
    DocumentChanged();
}
void EditorWorkspace::ApplyEffect()
{
    ThrowIfRejected(editor_->ReplaceEffects(effectForm.Apply(Document().Effects())));
    DocumentChanged();
}
void EditorWorkspace::ApplyEffectRow()
{
    const auto row = ListAnchor();
    if (!row)
    {
        ApplyEffect();
        return;
    }
    auto effects = Document().Effects();
    if (*row < effects.commands.size())
        effects.commands.erase(effects.commands.begin() + static_cast<std::ptrdiff_t>(*row));
    else if (*row - effects.commands.size() < effects.hitSoundChanges.size())
        effects.hitSoundChanges.erase(effects.hitSoundChanges.begin() +
                                      static_cast<std::ptrdiff_t>(*row - effects.commands.size()));
    else
        throw std::out_of_range("Effect row no longer exists.");
    ThrowIfRejected(editor_->ReplaceEffects(effectForm.Apply(effects)));
    DocumentChanged();
}
std::pair<double, double> EditorWorkspace::TimelineRangeMilliseconds() const
{
    double begin = 0, end = 1;
    const auto [first, last] = Document().NoteTimeRange();
    begin = std::min(begin, first.count() / 1000.0);
    end = std::max(end, last.count() / 1000.0);
    if (const auto music = analysis_.Data().sounds.find("Music"); music != analysis_.Data().sounds.end())
        end = std::max(end, music->second.durationSeconds * 1000.0);
    if (const auto duration = playback_.MusicDuration())
        end = std::max(end, duration->count() / 1000.0);
    return {begin, end};
}
void EditorWorkspace::SelectTool(int value)
{
    mode_->SelectTool(value);
    RequestRebuild();
}
void EditorWorkspace::Save()
{
    bool write = true;
    if (creating_)
    {
        // Create writes the pair, then the editor continues on the files it wrote.
        auto hitSounds = Document().Effects().hitSounds;
        auto created = mode_->CreateDocument(Document(), request_);
        // EditorView::SaveDocument picks the status line or the alert from the Error a refusal throws.
        if (auto *failure = std::get_if<CreationFailure>(&created))
            throw Error(std::move(*failure));
        auto opened = std::get<GameplayLaunchRequest>(std::move(created));
        auto document = mode_->OpenDocument(opened);
        request_ = std::move(opened);
        editor_ = std::move(document);
        creating_ = false;
        audioSourceRevision_ = editor_->AudioSourceRevision();
        analysis_.Invalidate();
        // Create takes only the metadata; a hit sound table typed before it is saved into the new YME.
        write = !hitSounds.empty();
        if (write)
        {
            auto effects = Document().Effects();
            effects.hitSounds = std::move(hitSounds);
            ThrowIfRejected(editor_->Replace(Document().Pattern(), std::move(effects)));
        }
        DocumentChanged();
    }
    // Save keeps reporting a refused save by throwing: EditorView::SaveDocument opens its failure alert from that.
    if (write)
        if (auto refused = editor_->Save())
            throw std::runtime_error(refused->message);
    const auto &effectPath = Document().Effects().sourcePath;
    request_.effectPath = effectPath.empty() ? std::nullopt : std::optional{effectPath};
    SetStatus({});
    savedPath_ = Document().SourcePath();
    RequestRebuild();
}
void EditorWorkspace::PlaceNote(MusicalPosition position)
{
    mode_->PlaceNote(*this, position);
}

std::filesystem::path EditorWorkspace::MusicMetadataPath() const
{
    return SongLayout::FindMusicMetadata(request_.SongFolder()).path;
}

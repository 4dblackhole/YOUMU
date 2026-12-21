#include "TaikoEditorMode.h"
#include "../../EditorSupport.h"
#include "../../EditorPatternCreation.h"
#include "Catalog/SongLayout.h"
#include "Parsing/ChartParser.h"
#include "TaikoEditorPlacement.h"
#include "TaikoEditorTool.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include <algorithm>
#include <limits>
#include <set>
using namespace PhantomCore;

using namespace editor_ui;

#include "Editing/ChartEditor.h"

namespace
{
    constexpr std::string_view NewDifficultyNeedsSong = "A new difficulty needs its song.";

    // The song's YMM: the one in the Music folder of the song folder being edited. None when there is not exactly one
    // or it does not read; the chart still opens, and the song values cannot be edited then.
    std::optional<MusicDocument> SongMusic(const GameplayLaunchRequest &request)
    {
        const auto folder = request.SongFolder();
        if (!folder)
            return std::nullopt;
        auto metadata = SongLayout::FindMusicMetadata(*folder);
        const auto *const path = std::get_if<std::filesystem::path>(&metadata);
        if (path == nullptr)
            return std::nullopt;
        auto parsed = ChartParser{}.ParseMusicFile(*path);
        if (!parsed.Succeeded())
            return std::nullopt;
        return std::move(parsed.document);
    }

    // The chart's editor with its song's YMM.
    std::unique_ptr<ChartEditor> WithSongMusic(ChartEditor chart, const GameplayLaunchRequest &request)
    {
        auto editor = std::make_unique<ChartEditor>(std::move(chart));
        if (auto music = SongMusic(request))
            editor->OpenMusic(std::move(*music));
        return editor;
    }
}

EditorDocumentOpen TaikoEditorMode::OpenDocument(const GameplayLaunchRequest &request) const
{
    const ChartParser parser;
    auto p = parser.ParsePatternFile(request.patternPath);
    ParseResult<EffectDocument> e;
    if (request.effectPath)
        e = parser.ParseEffectFile(*request.effectPath);
    else if (!p.document.effectFile.empty())
        e = parser.ParseEffectFile(request.patternPath.parent_path() / p.document.effectFile);
    if (!p.Succeeded() || !e.Succeeded())
        return std::string("Editor could not parse the selected chart.");
    if (p.document.mode != Id())
        return std::string("Selected chart is not a Taiko chart.");
    auto created = ChartEditor::TryCreate(std::move(p.document), std::move(e.document),
                                          RhythmDuration{static_cast<std::int64_t>(request.globalOffsetMs) * 1000});
    if (auto *error = std::get_if<EditError>(&created))
        return std::move(error->message);
    return WithSongMusic(std::get<ChartEditor>(std::move(created)), request);
}

EditorDocumentOpen TaikoEditorMode::NewDocument(const GameplayLaunchRequest &request) const
{
    if (!request.editorNewDifficulty)
        return std::string(NewDifficultyNeedsSong);
    // Taiko, 120 BPM, offset 0 and 4/4 with no notes, timing commands or effects (EditorSongSelect.md).
    PatternDocument pattern;
    pattern.mode = std::string(Id());
    // An empty pattern breaks no rule.
    auto created = ChartEditor::TryCreate(std::move(pattern), EffectDocument{},
                                          RhythmDuration{static_cast<std::int64_t>(request.globalOffsetMs) * 1000});
    return WithSongMusic(std::get<ChartEditor>(std::move(created)), request);
}

std::variant<GameplayLaunchRequest, CreationFailure> TaikoEditorMode::CreateDocument(
    const IEditorDocument &draft, const GameplayLaunchRequest &request) const
{
    if (!request.editorNewDifficulty)
        return CreationFailure{Failure::InvalidMetadata, std::string(NewDifficultyNeedsSong)};
    auto result = TryCreate(request.songsRoot, *request.editorNewDifficulty, draft.Pattern());
    if (auto *failure = std::get_if<CreationFailure>(&result))
        return std::move(*failure);
    const auto &created = std::get<SongCatalogPattern>(result);
    auto opened = request;
    opened.patternPath = created.patternPath;
    opened.effectPath = created.effectPath;
    opened.editorNewDifficulty.reset();
    return opened;
}

bool TaikoEditorMode::CancelInteraction() noexcept
{
    const bool hadInteraction = pending_.has_value() || selectionDrag_.has_value();
    selectionDrag_.reset();
    pending_.reset();
    hover_.reset();
    return hadInteraction;
}
void TaikoEditorMode::SelectTool(int value)
{
    selectionDrag_.reset();
    tool_ = value;
    hover_.reset();
    if (const auto *selected = Find(value))
    {
        noteGroup_ = static_cast<std::size_t>(selected->group);
        groupTools_.at(noteGroup_) = value;
    }
    else if (std::ranges::find(SelectTools, value) != SelectTools.end())
        selectTool_ = value;
    pending_.reset();
}

std::optional<RefusedBlockNote> TaikoEditorMode::FindRefusedNote(const IEditorDocument &document,
                                                                 const PatternDocument &pattern) const
{
    // A note beyond the last measure, too fine for the chart's fractions or off the clock has no time; the document's
    // own check refuses it and says so.
    const auto &timeline = document.Timeline();
    const auto timed = [&timeline](const PatternNote &note)
    { return note.position.measure < MaximumMeasureCount && !timeline.CheckPosition(note.position); };
    if (!std::ranges::all_of(pattern.notes, timed))
        return std::nullopt;
    const auto before = ResolveTaikoNotes(document.Notes(), timeline);
    const auto endNotes = NotesAtLongNoteEnds(before);
    std::set<std::size_t> uncomputable;
    for (std::size_t i = 0; i < before.notes.size(); ++i)
        if (before.roles[i].fate == LongNoteFate::Uncomputable)
            uncomputable.insert(before.notes[i].note.sourceOrder);
    const auto after = ResolveTaikoNotes(timeline.CompileNotes(pattern), timeline);
    // A block edit gives its notes new IDs, so a pair it brings is never one the document had.
    for (std::size_t i = 0; i < after.notes.size(); ++i)
    {
        const auto &note = after.notes[i];
        const auto id = note.note.sourceOrder;
        if (after.roles[i].fate == LongNoteFate::Uncomputable && !uncomputable.contains(id))
            return RefusedBlockNote{note.note.position, "Editor.longNoteTicksFormat"};
        if (after.places[i] == LongNotePlace::AtEnd && !endNotes.contains({id, note.timing}))
            return RefusedBlockNote{note.note.position, "Editor.noteAtLongEndFormat"};
    }
    return std::nullopt;
}

void TaikoEditorMode::TrackPointer(IEditorContext &state, const Point point)
{
    if (!pending_)
        return;
    const auto area = View(state).EditArea(areas_);
    if (!area || !area->Contains(point))
        return;
    const auto at = View(state).DragPosition(point);
    if (!at || at == hover_)
        return;
    hover_ = at;
    state.RequestRebuild();
}

std::optional<EditorMessage> TaikoEditorMode::PlaceNote(IEditorContext &state, MusicalPosition p)
{
    // A drawn grid position may lie off the clock or be too fine for the chart's fractions.
    const auto &timeline = state.Document().Timeline();
    if (auto refused = EditorMessage::From(timeline.CheckPosition(p)))
        return refused;
    // Realtime selection and placement keep the cursor and second-click grid fixed.
    if (View(state).SeeksOnPlace())
        if (auto refused = state.Seek(timeline.Compile(p).count() / 1000.0))
            return refused;
    // A tool that places no note (selection, inspection) only shows the new cursor.
    const auto *selected = Find(tool_);
    if (!selected)
    {
        state.RequestRebuild();
        return std::nullopt;
    }
    const int noteId = static_cast<int>(selected->note);
    if (FindTaikoNote(noteId)->longNote)
    {
        if (!pending_)
            pending_ = p;
        else
        {
            // References into pending_/p; both stay alive until pending_ is reset below.
            const auto &begin = std::min(*pending_, p);
            const auto &end = std::max(*pending_, p);
            const auto replaced = OverlappedNotes(state.Document(), begin, end);
            auto extra = ExtraData(*selected);
            if (auto refused = CheckPlacement(state.Document(), begin, noteId, end, {}, replaced, extra))
                return refused;
            if (auto refused = state.AddNote(begin, noteId, end, std::move(extra), replaced))
                return refused;
            pending_.reset();
            hover_.reset();
        }
    }
    else
    {
        // A note tool always places: what is there goes (selecting is the Select tool's).
        const auto replaced = OverlappedNotes(state.Document(), p, p);
        if (auto refused = CheckPlacement(state.Document(), p, noteId, {}, {}, replaced))
            return refused;
        if (auto refused = state.AddNote(p, noteId, {}, {}, replaced))
            return refused;
    }
    state.RequestRebuild();
    return std::nullopt;
}

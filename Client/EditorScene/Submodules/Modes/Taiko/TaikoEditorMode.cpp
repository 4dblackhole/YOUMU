#include "TaikoEditorMode.h"
#include "../../EditorSupport.h"
#include "../../EditorPatternCreation.h"
#include "Parsing/ChartParser.h"
#include "TaikoEditorPlacement.h"
#include "TaikoEditorTool.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include <algorithm>
#include <limits>
using namespace PhantomCore;

using namespace editor_ui;

#include "Editing/ChartEditor.h"

std::unique_ptr<IEditorDocument> TaikoEditorMode::OpenDocument(
    const GameplayLaunchRequest &request) const
{
    const ChartParser parser;
    auto p = parser.ParsePatternFile(request.patternPath);
    ParseResult<EffectDocument> e;
    if (request.effectPath)
        e = parser.ParseEffectFile(*request.effectPath);
    else if (!p.document.effectFile.empty())
        e = parser.ParseEffectFile(request.patternPath.parent_path() / p.document.effectFile);
    if (!p.Succeeded() || !e.Succeeded())
        throw std::runtime_error("Editor could not parse the selected chart.");
    if (p.document.mode != Id())
        throw std::invalid_argument("Selected chart is not a Taiko chart.");
    return std::make_unique<ChartEditor>(
        std::move(p.document), std::move(e.document),
        RhythmDuration{static_cast<std::int64_t>(request.globalOffsetMs) * 1000});
}

std::unique_ptr<IEditorDocument> TaikoEditorMode::NewDocument(const GameplayLaunchRequest &request) const
{
    if (!request.editorNewDifficulty)
        throw std::invalid_argument("A new difficulty needs its song.");
    // Taiko, 120 BPM, offset 0 and 4/4 with no notes, timing commands or effects (EditorSongSelect.md).
    PatternDocument pattern;
    pattern.mode = std::string(Id());
    return std::make_unique<ChartEditor>(std::move(pattern), EffectDocument{},
                                         RhythmDuration{static_cast<std::int64_t>(request.globalOffsetMs) * 1000});
}

std::variant<GameplayLaunchRequest, CreationFailure> TaikoEditorMode::CreateDocument(
    const IEditorDocument &draft, const GameplayLaunchRequest &request) const
{
    if (!request.editorNewDifficulty)
        throw std::invalid_argument("A new difficulty needs its song.");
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
    return hadInteraction;
}
void TaikoEditorMode::SelectTool(int value)
{
    selectionDrag_.reset();
    tool_ = value;
    if (const auto *selected = Find(value))
    {
        groupTools_[static_cast<std::size_t>(selected->group)] = value;
    }
    pending_.reset();
}

std::optional<MusicalPosition> TaikoEditorMode::FindRefusedNote(const IEditorDocument &document,
                                                                const PatternDocument &pattern) const
{
    // A note beyond the last measure has no time; the document's own check refuses it and says so.
    if (!std::ranges::all_of(pattern.notes, [](const PatternNote &note) { return note.position.measure < MaximumMeasureCount; }))
        return std::nullopt;
    const auto before = NotesAtLongNoteEnds(ResolveTaikoNotes(document.Notes()));
    const auto after = ResolveTaikoNotes(document.Timeline().CompileNotes(pattern));
    // A block edit gives its notes new IDs, so a pair it brings is never one the document had.
    for (std::size_t i = 0; i < after.notes.size(); ++i)
    {
        const auto &note = after.notes[i];
        if (after.places[i] == LongNotePlace::AtEnd && !before.contains({note.note.sourceOrder, note.timing}))
            return note.note.position;
    }
    return std::nullopt;
}

void TaikoEditorMode::SelectNoteAt(IEditorContext &state, const MusicalPosition position)
{
    std::vector<const CompiledPatternNote *> found;
    state.Document().NotesInMeasures(position.measure, position.measure + 1, found);
    const auto head = std::ranges::find_if(found, [position](const CompiledPatternNote *note) {
        return note->note.position == position && note->note.actionType != LongNoteTailAction;
    });
    if (head == found.end())
        return;
    const std::array ids{(*head)->note.sourceOrder};
    state.SelectNotes(ids);
}

std::optional<EditError> TaikoEditorMode::PlaceNote(IEditorContext &state, MusicalPosition p)
{
    // Realtime selection and placement keep the cursor and second-click grid fixed.
    if (View(state).SeeksOnPlace())
        if (auto refused = state.Seek(state.Document().Timeline().Compile(p).count() / 1000.0))
            return refused;
    if (tool_ == 0)
    {
        state.RequestRebuild();
        return std::nullopt;
    }
    const auto *selected = Find(tool_);
    if (!selected)
        throw std::invalid_argument("Unknown editor note tool.");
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
            if (auto refused = CheckPlacement(state.Document(), begin, noteId, end, {}, replaced))
                return refused;
            if (auto refused = state.AddNote(begin, noteId, end, ExtraData(*selected), replaced))
                return refused;
            pending_.reset();
            SelectNoteAt(state, begin);
        }
    }
    else
    {
        // Placing the same ordinary note on itself keeps it, with its ID and options.
        const auto replaced = OverlappedNotes(state.Document(), p, p);
        if (!IsSameOrdinaryNote(state.Document(), replaced, p, noteId))
        {
            if (auto refused = CheckPlacement(state.Document(), p, noteId, {}, {}, replaced))
                return refused;
            if (auto refused = state.AddNote(p, noteId, {}, {}, replaced))
                return refused;
        }
        // The placed note, or the same one already there, is the one the Inspector edits.
        SelectNoteAt(state, p);
    }
    state.RequestRebuild();
    return std::nullopt;
}

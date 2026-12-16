#include "TaikoEditorNoteInspector.h"
#include "../../EditorSupport.h"
#include "Taiko/Submodules/TaikoNoteOptions.h"
#include "TaikoEditorPlacement.h"
#include "TaikoEditorTool.h"
using namespace editor_ui;
namespace
{

    void SetOption(PatternNote &note, std::string_view name, std::string value, bool removeBare = false)
    {
        std::erase_if(
            note.extraData,
            [&](const std::string &field)
            {
                const auto equals = field.find('=');
                return equals != std::string::npos
                           ? EqualsInsensitive(Trim(std::string_view(field).substr(0, equals)), name)
                           : removeBare &&
                                 std::ranges::all_of(Trim(field), [](char c) { return c >= '0' && c <= '9'; });
            });
        if (!value.empty())
            note.extraData.push_back(std::string(name) + "=" + value);
    }
    // Why a typed hit count or tick division is refused, or nothing.
    std::optional<EditorMessage> CheckCount(const std::string &value, bool allowAuto)
    {
        if (value.empty() && allowAuto)
            return std::nullopt;
        const auto count = ParseInteger(value);
        if (const auto *rejected = std::get_if<EditorMessage>(&count))
            return *rejected;
        const auto typed = std::get<std::int64_t>(count);
        if (typed < 1 || typed > MaximumNoteCount)
            return EditorMessage::Keyed("Editor.errors.noteDivisionRange");
        return std::nullopt;
    }
    [[nodiscard]] TaikoEditorNoteInspector::Draft DraftOf(const EditorNoteSelection &selected)
    {
        const auto &note = selected.head.note;
        TaikoEditorNoteInspector::Draft draft;
        draft.startMeasure = std::to_string(note.position.measure + 1);
        draft.startBeat = Fraction(note.position.fraction);
        draft.endMeasure = selected.tail ? std::to_string(selected.tail->note.position.measure + 1) : "";
        draft.endBeat = selected.tail ? Fraction(selected.tail->note.position.fraction) : "";
        draft.tool = note.keyType;
        if (note.keyType == static_cast<int>(TaikoNoteType::Buzz))
        {
            std::vector<Diagnostic> diagnostics;
            if (ReadBuzzAction(note, diagnostics) == TaikoAction::Kat)
                draft.tool = KatBuzzTool;
        }
        draft.hitCount = std::string(FindOption(note, "HitCount").value_or(""));
        if (draft.hitCount.empty())
            for (const auto &field : note.extraData)
                if (field.find('=') == std::string::npos)
                {
                    draft.hitCount = std::string(Trim(field));
                    break;
                }
        draft.tickDivision = std::string(FindOption(note, "TickDivision").value_or("16"));
        draft.hitSound = note.hitSound;
        return draft;
    }
} // namespace

std::optional<std::size_t> AutoHitCount(const MusicalTimeline &timeline, const MusicalPosition begin,
                                        const MusicalPosition end)
{
    constexpr std::size_t HitsInWholeNote = 12;
    const auto count = timeline.TryCountSubdivisions(begin, end, HitsInWholeNote);
    if (const auto *steps = std::get_if<std::size_t>(&count))
        return std::max(std::size_t{1}, *steps);
    return std::nullopt;
}

void TaikoEditorNoteInspector::Select(const IEditorDocument &document, std::size_t id)
{
    selected_ = document.FindNote(id);
    draft_ = original_ = {};
    revision_.reset();
    static_cast<void>(Read(document));
}

void TaikoEditorNoteInspector::Clear() noexcept
{
    selected_.reset();
}

const EditorNoteSelection *TaikoEditorNoteInspector::Read(const IEditorDocument &document)
{
    if (!selected_ || revision_ == document.Revision())
        return selected_ ? &*selected_ : nullptr;
    selected_ = document.FindNote(selected_->head.note.sourceOrder);
    revision_ = document.Revision();
    if (!selected_)
        return nullptr;
    // What was typed and not applied stays over a change from elsewhere (an undo, a timing edit).
    const bool changed = draft_ != original_;
    original_ = DraftOf(*selected_);
    if (!changed)
        draft_ = original_;
    return &*selected_;
}

std::optional<EditorMessage> TaikoEditorNoteInspector::Apply(IEditorContext &state)
{
    if (Read(state.Document()) == nullptr)
        return EditorMessage::Keyed("Editor.errors.noteGone");
    const auto *tool = Find(draft_.tool);
    if (!tool)
        return EditorMessage::Keyed("Editor.errors.unknownNoteType");
    const auto *sourceTool = Find(selected_->head.note.keyType);
    if (!sourceTool || tool->group != sourceTool->group)
        return EditorMessage::Keyed("Editor.errors.noteTypeGroup");
    auto head = selected_->head.note;
    const auto start = ParsePosition(draft_.startMeasure, draft_.startBeat);
    if (const auto *rejected = std::get_if<EditorMessage>(&start))
        return *rejected;
    head.position = std::get<MusicalPosition>(start);
    head.keyType = static_cast<int>(tool->note);
    head.hitSound = draft_.hitSound;
    std::optional<MusicalPosition> end;
    if (FindTaikoNote(head.keyType)->longNote)
    {
        if (draft_.endMeasure.empty() || draft_.endBeat.empty())
            return EditorMessage::Keyed("Editor.errors.longNoteEnd");
        const auto typedEnd = ParsePosition(draft_.endMeasure, draft_.endBeat);
        if (const auto *rejected = std::get_if<EditorMessage>(&typedEnd))
            return *rejected;
        end = std::get<MusicalPosition>(typedEnd);
    }
    // A kind of the same group may count hits where the note had ticks (Roll and Tick Roll): the other goes.
    if (UsesHitCount(draft_.tool))
    {
        if (auto refused = CheckCount(draft_.hitCount, true))
            return refused;
        SetOption(head, "HitCount", draft_.hitCount, true);
    }
    else
        SetOption(head, "HitCount", "", true);
    if (UsesTickDivision(draft_.tool))
    {
        if (auto refused = CheckCount(draft_.tickDivision, false))
            return refused;
        SetOption(head, "TickDivision", draft_.tickDivision);
    }
    else
        SetOption(head, "TickDivision", "");
    if (head.keyType == static_cast<int>(TaikoNoteType::Buzz))
        SetOption(head, "Action", draft_.tool == KatBuzzTool ? "Kat" : "Don");
    const bool counted = UsesHitCount(draft_.tool);
    if (counted && !end)
        return EditorMessage::Keyed("Editor.errors.countedNoteEnd");
    // The placement check also refuses a long note whose ticks cannot be computed, so its hit count has a length.
    if (auto refused =
            CheckPlacement(state.Document(), head.position, head.keyType, end, head.sourceOrder, {}, head.extraData))
        return refused;
    // A counted note has its end (refused above otherwise).
    if (counted && end)
    {
        const auto automatic = AutoHitCount(state.Document().Timeline(), head.position, *end);
        if (!automatic)
            return EditorMessage::Keyed("Editor.errors.longNoteTicks");
        std::vector<Diagnostic> diagnostics;
        if (!ReadHitCount(head, *automatic, diagnostics))
            return EditorMessage::Literal(diagnostics.front().message);
    }
    const auto id = head.sourceOrder;
    if (auto refused = state.UpdateNote(id, std::move(head), end))
        return refused;
    // The document has it now: the draft is its values again.
    draft_ = original_;
    static_cast<void>(Read(state.Document()));
    return std::nullopt;
}

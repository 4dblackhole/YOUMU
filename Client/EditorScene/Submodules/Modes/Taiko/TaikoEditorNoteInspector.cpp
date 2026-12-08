#include "TaikoEditorNoteInspector.h"
#include "../../EditorSupport.h"
#include "Taiko/Submodules/TaikoNoteOptions.h"
#include "TaikoEditorPlacement.h"
#include "TaikoEditorTool.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include <format>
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
    std::optional<EditError> CheckCount(const std::string &value, bool allowAuto)
    {
        if (value.empty() && allowAuto)
            return std::nullopt;
        const auto count = ParseInteger(value);
        if (const auto *rejected = std::get_if<std::string>(&count))
            return EditError{*rejected};
        const auto typed = std::get<std::int64_t>(count);
        if (typed < 1 || typed > 1024)
            return EditError{"Note count/division must be 1..1024."};
        return std::nullopt;
    }
} // namespace

void TaikoEditorNoteInspector::Select(const IEditorDocument &document, std::size_t id)
{
    selected_ = document.FindNote(id);
    draftChanged_ = false;
    revision_.reset();
    Refresh(document);
}
bool TaikoEditorNoteInspector::Clear() noexcept
{
    const bool hadSelection = selected_.has_value();
    selected_.reset();
    draftChanged_ = false;
    return hadSelection;
}
bool TaikoEditorNoteInspector::IsSelected(std::size_t id) const noexcept
{
    if (!selected_)
        return false;
    const bool tailSelected = selected_->tail && selected_->tail->note.sourceOrder == id;
    return selected_->head.note.sourceOrder == id || tailSelected;
}
void TaikoEditorNoteInspector::Refresh(const IEditorDocument &document)
{
    if (!selected_ || revision_ == document.Revision())
        return;
    selected_ = document.FindNote(selected_->head.note.sourceOrder);
    revision_ = document.Revision();
    if (!selected_ || draftChanged_)
        return;
    const auto &note = selected_->head.note;
    draft_.startMeasure = std::to_string(note.position.measure + 1);
    draft_.startBeat = Fraction(note.position.fraction);
    draft_.endMeasure = selected_->tail ? std::to_string(selected_->tail->note.position.measure + 1) : "";
    draft_.endBeat = selected_->tail ? Fraction(selected_->tail->note.position.fraction) : "";
    draft_.tool = note.keyType;
    if (note.keyType == static_cast<int>(TaikoNoteType::Buzz))
    {
        std::vector<Diagnostic> diagnostics;
        if (ReadBuzzAction(note, diagnostics) == TaikoAction::Kat)
            draft_.tool = KatBuzzTool;
    }
    draft_.hitCount = std::string(FindOption(note, "HitCount").value_or(""));
    if (draft_.hitCount.empty())
        for (const auto &field : note.extraData)
            if (field.find('=') == std::string::npos)
            {
                draft_.hitCount = std::string(Trim(field));
                break;
            }
    draft_.tickDivision = std::string(FindOption(note, "TickDivision").value_or("16"));
    draft_.hitSound = note.hitSound;
}
void TaikoEditorNoteInspector::Field(IEditorModeCanvas &canvas, IEditorContext &state,
                                     const TextCatalog &catalog, float y, std::wstring_view label,
                                     std::string &value, float x, float width)
{
    static_cast<void>(catalog);
    canvas.TextField({x, y + 20, width, 32}, std::wstring(label), Wide(value),
                     [this, &state, &value](const std::string &typed) -> std::optional<std::string>
                     {
                         value = typed;
                         draftChanged_ = true;
                         state.RequestRebuild();
                         return std::nullopt;
                     },
                     true);
}
void TaikoEditorNoteInspector::PositionFields(IEditorModeCanvas &canvas, IEditorContext &state,
                                              const TextCatalog &catalog, const PhantomCore::Rect &body, float y,
                                              std::wstring_view label, std::string &measure, std::string &beat)
{
    const auto &text = TaikoEditor(catalog);
    const float half = (body.width - 8) * .5F;
    Field(canvas, state, catalog, y, std::wstring(label) + L" " + std::wstring(text.measure), measure, body.x, half);
    Field(canvas, state, catalog, y, text.beatPosition, beat, body.x + half + 8, half);
}
void TaikoEditorNoteInspector::Draw(IEditorModeCanvas &canvas, IEditorContext &state,
                                    const TextCatalog &catalog)
{
    Refresh(state.Document());
    const auto &text = TaikoEditor(catalog);
    // The note panel draws only while it is open (the common view gives its body then).
    const auto panel = canvas.Areas().inspector;
    if (!panel)
        return;
    const PhantomCore::Rect body = *panel;
    if (!selected_)
    {
        canvas.Text({body.x, body.y, body.width, 40}, std::wstring(text.selectNoteHelp), 13, ui_colors::theme::Caption);
        return;
    }
    const auto millisecondsText = [&catalog](double milliseconds) {
        return std::vformat(catalog.Get("Result.millisecondsFormat"), std::make_wformat_args(milliseconds));
    };
    canvas.Button({body.x, body.y, body.width, 30}, std::wstring(Name(draft_.tool, text.toolVariants)),
                  [this, &state]
                  {
                      draft_.tool = NextInGroup(draft_.tool);
                      draftChanged_ = true;
                      state.RequestRebuild();
                  });
    const auto &head = selected_->head;
    float y = body.y + 42;
    PositionFields(canvas, state, catalog, body, y, text.startPosition, draft_.startMeasure, draft_.startBeat);
    canvas.Text({body.x, y + 56, body.width, 18}, millisecondsText(head.timing.count() / 1000.0), 13,
                ui_colors::theme::InkSoft);
    y += 80;
    const auto *tool = Find(draft_.tool);
    if (tool && FindTaikoNote(static_cast<int>(tool->note))->longNote)
    {
        PositionFields(canvas, state, catalog, body, y, text.endPosition, draft_.endMeasure, draft_.endBeat);
        if (selected_->tail)
            canvas.Text({body.x, y + 56, body.width, 18}, millisecondsText(selected_->tail->timing.count() / 1000.0),
                        13, ui_colors::theme::InkSoft);
        y += 80;
    }
    const float half = (body.width - 8) * .5F;
    if (UsesHitCount(draft_.tool))
        Field(canvas, state, catalog, y, text.hitCount, draft_.hitCount, body.x, half);
    if (UsesTickDivision(draft_.tool))
        Field(canvas, state, catalog, y, text.tickDivision, draft_.tickDivision, body.x, half);
    const bool counted = UsesHitCount(draft_.tool) || UsesTickDivision(draft_.tool);
    Field(canvas, state, catalog, y, text.hitSound, draft_.hitSound, counted ? body.x + half + 8 : body.x,
          counted ? half : body.width);
    y += 60;
    if (selected_->tail && UsesTickDivision(head.note.keyType))
    {
        std::vector<Diagnostic> diagnostics;
        const auto division = ReadPositiveOption(head.note, "TickDivision", 16, diagnostics);
        if (division)
        {
            auto count = state.Document().Timeline().CountSubdivisions(head.note.position,
                                                                       selected_->tail->note.position, *division);
            if (head.note.keyType == static_cast<int>(TaikoNoteType::Buzz) && count != 0)
                --count;
            canvas.Text({body.x, y, body.width, 20}, std::wstring(text.tickCount) + L" " + std::to_wstring(count), 13,
                        ui_colors::theme::InkSoft);
        }
    }
    const float actions = body.y + body.height - 32;
    canvas.Button({body.x + body.width - 96, actions, 96, 32}, std::wstring(text.apply),
                  [this, &state] { state.ReportRefusal(Apply(state)); }, true);
    canvas.Button({body.x + body.width - 96 - 8 - 96, actions, 96, 32}, std::wstring(text.resetDraft),
                  [this, &state]
                  {
                      Select(state.Document(), selected_->head.note.sourceOrder);
                      state.RequestRebuild();
                  });
}
std::optional<EditError> TaikoEditorNoteInspector::Apply(IEditorContext &state)
{
    Refresh(state.Document());
    if (!selected_)
        return EditError{"Selected note no longer exists."};
    const auto *tool = Find(draft_.tool);
    if (!tool)
        return EditError{"Unknown Taiko note type."};
    const auto *sourceTool = Find(selected_->head.note.keyType);
    if (!sourceTool || tool->group != sourceTool->group)
        return EditError{"Note type changes must stay within the selected note's tool group."};
    auto head = selected_->head.note;
    const auto start = ParsePosition(draft_.startMeasure, draft_.startBeat);
    if (const auto *rejected = std::get_if<std::string>(&start))
        return EditError{*rejected};
    head.position = std::get<MusicalPosition>(start);
    head.keyType = static_cast<int>(tool->note);
    head.hitSound = draft_.hitSound;
    std::optional<MusicalPosition> end;
    if (FindTaikoNote(head.keyType)->longNote)
    {
        if (draft_.endMeasure.empty() || draft_.endBeat.empty())
            return EditError{"A long note requires an end measure and beat."};
        const auto typedEnd = ParsePosition(draft_.endMeasure, draft_.endBeat);
        if (const auto *rejected = std::get_if<std::string>(&typedEnd))
            return EditError{*rejected};
        end = std::get<MusicalPosition>(typedEnd);
    }
    if (UsesHitCount(draft_.tool))
    {
        if (auto refused = CheckCount(draft_.hitCount, true))
            return refused;
        SetOption(head, "HitCount", draft_.hitCount, true);
    }
    if (UsesTickDivision(draft_.tool))
    {
        if (auto refused = CheckCount(draft_.tickDivision, false))
            return refused;
        SetOption(head, "TickDivision", draft_.tickDivision);
    }
    if (head.keyType == static_cast<int>(TaikoNoteType::Buzz))
        SetOption(head, "Action", draft_.tool == KatBuzzTool ? "Kat" : "Don");
    if (UsesHitCount(draft_.tool))
    {
        if (!end)
            return EditError{"A counted note requires an end position."};
        std::vector<Diagnostic> diagnostics;
        if (!ReadHitCount(head, state.Document().Timeline().CountSubdivisions(head.position, *end, 12),
                                   diagnostics))
            return EditError{diagnostics.front().message};
    }
    if (auto refused = CheckPlacement(state.Document(), head.position, head.keyType, end, head.sourceOrder))
        return refused;
    const auto id = head.sourceOrder;
    if (auto refused = state.UpdateNote(id, std::move(head), end))
        return refused;
    draftChanged_ = false;
    revision_.reset();
    Refresh(state.Document());
    return std::nullopt;
}

#include "TaikoEditorNotePanel.h"
#include "../../ComposeAutomationTrack.h"
#include "../../EditorNodes.h"
#include "../../EditorSupport.h"
#include "Presentation/DisplayText.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include "Taiko/Submodules/TaikoNoteOptions.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <cmath>
#include <format>

using namespace PhantomCore;
using namespace editor_ui;

namespace
{
    namespace theme = ui_colors::theme;
    // Rows of a caption and its controls under each other, the kind's pictures over them.
    constexpr float RowHeight = 24, FieldHeight = 22, CaptionWidth = 64, Gap = 4;
    constexpr float KindWidth = 38, KindsGap = 4, StepWidth = 22, AutoWidth = 48, TickPrefixWidth = 14, TicksWidth = 56;
    // A position's time after its two fields.
    constexpr float TimeWidth = 72;
    constexpr float ActionWidth = 80, ActionHeight = 24, ActionGap = 8;
    // The counts by kind, in two columns.
    constexpr float CountRowHeight = 16, CountColumnGap = 16, AbsentAlpha = .4F;
    constexpr float CaptionSize = 12, ValueSize = 13, NameSize = 14;
    constexpr std::uint16_t CaptionWeight = 600, ValueWeight = 700, NameWeight = 800;

    [[nodiscard]] EditorFormText CaptionLook(const Color color)
    {
        return {CaptionSize, color, CaptionWeight, TextAlignment::Leading, false};
    }

    [[nodiscard]] Color Present(Color color, const bool present) noexcept
    {
        color.alpha *= present ? 1.0F : AbsentAlpha;
        return color;
    }

    // The one note that is selected, by its head's ID; none for none or several. A long note is its two ends.
    [[nodiscard]] std::optional<std::size_t> SelectedNote(const IEditorContext &state)
    {
        const auto &ids = state.SelectedNoteIds();
        if (ids.empty() || ids.size() > 2)
            return std::nullopt;
        const auto note = state.Document().FindNote(*ids.begin());
        if (!note)
            return std::nullopt;
        const std::size_t ends = note->tail ? 2 : 1;
        return ids.size() <= ends ? std::optional{note->head.note.sourceOrder} : std::nullopt;
    }

    [[nodiscard]] std::size_t ToolIndex(const PatternNote &note)
    {
        std::vector<Diagnostic> diagnostics;
        const bool buzz = note.keyType == static_cast<int>(TaikoNoteType::Buzz);
        const bool katBuzz = buzz && ReadBuzzAction(note, diagnostics) == TaikoAction::Kat;
        const Tool *tool = Find(katBuzz ? KatBuzzTool : note.keyType);
        return tool != nullptr ? static_cast<std::size_t>(tool - Tools.data()) : Tools.size();
    }

    // A typed position in the chart's time; none while it is not one.
    [[nodiscard]] std::optional<MusicalPosition> TypedPosition(const std::string &measure, const std::string &beat)
    {
        const auto typed = ParsePosition(measure, beat);
        const auto *position = std::get_if<MusicalPosition>(&typed);
        const bool reachable = position != nullptr && position->measure < MaximumMeasureCount;
        return reachable ? std::optional{*position} : std::nullopt;
    }

    [[nodiscard]] std::optional<std::size_t> TypedCount(const std::string &value)
    {
        const auto count = TryInteger(value);
        const bool usable = count && *count >= 1 && *count <= MaximumNoteCount;
        return usable ? std::optional{static_cast<std::size_t>(*count)} : std::nullopt;
    }
} // namespace

TaikoEditorNotePanel::Row TaikoEditorNotePanel::RowAt(const Rect body, const float y) noexcept
{
    return {{body.x, y, CaptionWidth, RowHeight},
            {body.x + CaptionWidth, y + (RowHeight - FieldHeight) * .5F, body.width - CaptionWidth, FieldHeight}};
}

void TaikoEditorNotePanel::Show(IEditorModeForm &form, IEditorContext &state, const TextCatalog &catalog)
{
    const auto panel = form.Areas().inspector;
    if (!panel)
        return;
    const Lent lent{form, state, catalog};
    // The selection says which note is edited; its draft lasts while it is the one selected.
    const auto selected = SelectedNote(state);
    if (selected != edited_)
    {
        if (selected)
            inspector_.Select(state.Document(), *selected);
        else
            inspector_.Clear();
        edited_ = selected;
    }
    const EditorNoteSelection *note = inspector_.Read(state.Document());
    Shape shape{.body = {panel->x, panel->y, panel->width, panel->height}, .texts = catalog.Revision()};
    KindCounts counts{};
    if (note != nullptr)
    {
        shape.what = What::Note;
        const int kind = inspector_.Form().tool;
        if (const Tool *tool = Find(kind))
            shape.group = tool->group;
        shape.hits = UsesHitCount(kind);
        shape.ticks = UsesTickDivision(kind);
    }
    else
    {
        const auto &ids = state.SelectedNoteIds();
        shape.what = ids.empty() ? What::Chart : What::Notes;
        state.Document().VisitNotes([&](const CompiledPatternNote &each) {
            const bool counted = ids.empty() || ids.contains(each.note.sourceOrder);
            if (each.note.actionType == LongNoteTailAction || !counted)
                return;
            if (const std::size_t tool = ToolIndex(each.note); tool < counts.size())
                ++counts[tool];
        });
        std::ranges::transform(counts, shape.present.begin(), [](const std::size_t count) { return count != 0; });
    }
    // The form also forgets its rows by itself (a new look); the rows are then declared again.
    const Id first = shape.what == What::Note ? note_.name : counts_.total;
    if (shape_ != shape || !form.Holds(first))
    {
        form.Reset();
        kinds_.clear();
        shape_ = shape;
        if (note != nullptr)
            DeclareNote(lent, *panel, shape.group);
        else
            DeclareCounts(lent, *panel, shape);
    }
    if (note != nullptr)
        ShowNote(lent);
    else
        ShowCounts(lent, counts);
}

TaikoEditorNotePanel::Id TaikoEditorNotePanel::Caption(const Lent &lent, const Row &row,
                                                      const std::wstring_view text) const
{
    return lent.form->Label(row.caption, std::wstring(text), CaptionLook(theme::Caption));
}

TaikoEditorNotePanel::Id TaikoEditorNotePanel::Value(const Lent &lent, const Rect rect,
                                                    const TextAlignment alignment) const
{
    return lent.form->Label(rect, L"", {ValueSize, theme::Ink, ValueWeight, alignment, true});
}

TaikoEditorNotePanel::Id TaikoEditorNotePanel::DraftField(const Lent &lent, const Rect rect, std::string Draft::*value)
{
    return lent.form->Field(rect, L"", true,
                           [this, value](const std::string &typed) -> std::optional<EditorMessage>
                           {
                               inspector_.Form().*value = typed;
                               return std::nullopt;
                           });
}

void TaikoEditorNotePanel::DeclareKinds(const Lent &lent, const Rect body, const Group group)
{
    // One blank tab for each kind of the note's group; the mode draws their pictures.
    std::vector<int> tools;
    for (const Tool &tool : Tools)
        if (tool.group == group)
            tools.push_back(tool.id);
    const float width = KindWidth * static_cast<float>(tools.size()) + KindsGap * static_cast<float>(tools.size() - 1);
    const Rect row{body.x + body.width - width, body.y, width, RowHeight};
    note_.kind = lent.form->Choice(row, std::vector<std::wstring>(tools.size()),
                                  [this, lent, tools](const std::size_t index)
                                  {
                                      const int tool = inspector_.Form().tool = tools[index];
                                      ShowNote(lent);
                                      // Roll and Tick Roll share a group but not their row (Hits, Tick): the panel
                                      // declares its rows again once this press is over.
                                      const bool hits = shape_ && shape_->hits == UsesHitCount(tool);
                                      const bool ticks = shape_ && shape_->ticks == UsesTickDivision(tool);
                                      if (!hits || !ticks)
                                          lent.state->RequestRebuild();
                                  });
    for (std::size_t i = 0; i < tools.size(); ++i)
        kinds_.push_back(
            {{row.x + (KindWidth + KindsGap) * static_cast<float>(i), row.y, KindWidth, RowHeight}, tools[i]});
}

void TaikoEditorNotePanel::DeclarePosition(const Lent &lent, const Row &row, std::string Draft::*measure,
                                           std::string Draft::*beat, Id &measureId, Id &beatId, Id &timeId)
{
    const float width = (row.cell.width - TimeWidth - Gap * 2) * .5F;
    measureId = DraftField(lent, {row.cell.x, row.cell.y, width, FieldHeight}, measure);
    beatId = DraftField(lent, {row.cell.x + width + Gap, row.cell.y, width, FieldHeight}, beat);
    timeId = Value(lent, {row.cell.x + row.cell.width - TimeWidth, row.caption.y, TimeWidth, RowHeight},
                   TextAlignment::Trailing);
}

void TaikoEditorNotePanel::DeclareHits(const Lent &lent, const Row &row)
{
    // − the count +, then Auto, which leaves the count to the length.
    const Rect &cell = row.cell;
    const float autoX = cell.x + cell.width - AutoWidth, moreX = autoX - Gap - StepWidth;
    const float fieldX = cell.x + StepWidth + Gap;
    const auto step = [this, lent](const int by) {
        inspector_.Form().hitCount = StepHits(lent, inspector_.Form().hitCount, by);
        ShowNote(lent);
    };
    static_cast<void>(lent.form->PanelButton({cell.x, cell.y, StepWidth, FieldHeight},
                                             std::wstring(display_text::Minus), false, [step] { step(-1); }));
    note_.hits = DraftField(lent, {fieldX, cell.y, moreX - Gap - fieldX, FieldHeight}, &Draft::hitCount);
    lent.form->SetStep(note_.hits,
                      [this, lent](const std::string &typed, const int by) { return StepHits(lent, typed, by); });
    static_cast<void>(lent.form->PanelButton({moreX, cell.y, StepWidth, FieldHeight}, std::wstring(display_text::Plus),
                                            false, [step] { step(1); }));
    note_.autoHits = lent.form->PanelButton({autoX, cell.y, AutoWidth, FieldHeight},
                                           std::wstring(TaikoEditor(*lent.catalog).autoHits), false, [this, lent] {
                                               inspector_.Form().hitCount.clear();
                                               ShowNote(lent);
                                           });
}

void TaikoEditorNotePanel::DeclareActions(const Lent &lent, const Rect body)
{
    const auto text = TaikoEditor(*lent.catalog);
    const float y = body.y + body.height - ActionHeight, applyX = body.x + body.width - ActionWidth;
    note_.revert = lent.form->PanelButton({applyX - ActionGap - ActionWidth, y, ActionWidth, ActionHeight},
                                         std::wstring(lent.catalog->Get("Editor.revert")), false, [this, lent] {
                                             inspector_.Revert();
                                             ShowNote(lent);
                                         });
    note_.apply =
        lent.form->PanelButton({applyX, y, ActionWidth, ActionHeight},
                               std::wstring(lent.catalog->Get("Editor.applyRow")), true, [this, lent] { Apply(lent); });
    lent.form->OnTyped([this, lent] { ShowTyped(lent); });
    lent.form->OnSubmitted([this, lent] { Apply(lent); });
}

void TaikoEditorNotePanel::DeclareNote(const Lent &lent, const Rect body, const std::optional<Group> group)
{
    note_ = {};
    const auto text = TaikoEditor(*lent.catalog);
    const int tool = inspector_.Form().tool;
    note_.name = lent.form->Label({body.x, body.y, body.width, RowHeight}, L"",
                                 {NameSize, theme::Ink, NameWeight, TextAlignment::Leading, false});
    if (group)
        DeclareKinds(lent, body, *group);
    float y = body.y + RowHeight + Gap;
    const auto next = [&](const std::wstring_view caption) {
        const Row row = RowAt(body, y);
        static_cast<void>(Caption(lent, row, caption));
        y += RowHeight;
        return row;
    };
    DeclarePosition(lent, next(lent.catalog->Get("Editor.position")), &Draft::startMeasure, &Draft::startBeat,
                    note_.startMeasure, note_.startBeat, note_.startTime);
    if (const Tool *known = Find(tool); known != nullptr && FindTaikoNote(static_cast<int>(known->note))->longNote)
        DeclarePosition(lent, next(lent.catalog->Get("Editor.areaEnd")), &Draft::endMeasure, &Draft::endBeat,
                        note_.endMeasure, note_.endBeat, note_.endTime);
    if (UsesHitCount(tool))
        DeclareHits(lent, next(text.hitCount));
    if (UsesTickDivision(tool))
    {
        const Row row = next(text.tickDivision);
        const Rect &cell = row.cell;
        static_cast<void>(lent.form->Label({cell.x, row.caption.y, TickPrefixWidth, RowHeight}, L"1/",
                                          {ValueSize, theme::Caption, ValueWeight, TextAlignment::Leading, true}));
        note_.tick = DraftField(lent,
                                {cell.x + TickPrefixWidth, cell.y, cell.width - TickPrefixWidth - TicksWidth - Gap,
                                 FieldHeight},
                                &Draft::tickDivision);
        note_.ticks = Value(lent, {cell.x + cell.width - TicksWidth, row.caption.y, TicksWidth, RowHeight},
                            TextAlignment::Trailing);
    }
    note_.hitSound = DraftField(lent, next(text.hitSound).cell, &Draft::hitSound);
    const Row speed = next(text.speed);
    note_.speed = Value(lent, {speed.cell.x, speed.caption.y, speed.cell.width, RowHeight}, TextAlignment::Leading);
    const Row volume = next(lent.catalog->Get("Editor.channelVolume"));
    note_.volume = Value(lent, {volume.cell.x, volume.caption.y, volume.cell.width, RowHeight}, TextAlignment::Leading);
    DeclareActions(lent, body);
}

void TaikoEditorNotePanel::ShowNote(const Lent &lent)
{
    const EditorNoteSelection *note = inspector_.Read(lent.state->Document());
    if (note == nullptr)
        return;
    const Draft &draft = inspector_.Form();
    IEditorModeForm &form = *lent.form;
    form.SetText(note_.name, std::wstring(Name(draft.tool, TaikoEditor(*lent.catalog).toolVariants)));
    const auto kind = std::ranges::find(kinds_, draft.tool, &KindPlace::tool);
    if (kind != kinds_.end())
        form.SetChosen(note_.kind, static_cast<std::size_t>(kind - kinds_.begin()));
    for (const auto &[id, value] : {std::pair{note_.startMeasure, &Draft::startMeasure},
                                    std::pair{note_.startBeat, &Draft::startBeat},
                                    std::pair{note_.endMeasure, &Draft::endMeasure},
                                    std::pair{note_.endBeat, &Draft::endBeat}, std::pair{note_.hits, &Draft::hitCount},
                                    std::pair{note_.tick, &Draft::tickDivision},
                                    std::pair{note_.hitSound, &Draft::hitSound}})
        form.SetText(id, utf8::ToWideLossy(draft.*value));
    // What plays at the note's time, read only.
    const auto &document = lent.state->Document();
    const auto &at = note->head;
    auto &display = lent.state->DisplayValues();
    const double scroll = display.EffectValueAt(document, EffectCommandType::ScrollSpeed, at.note.position);
    const double own = display.EffectValueAt(document, EffectCommandType::NoteSpeed, at.note.position);
    form.SetText(note_.speed, std::format(L"{:.2f} · {:.2f}", scroll, own));
    const std::string_view bus = UsesTickDivision(draft.tool) ? "TickSound" : "HitSound";
    const auto &track = lent.state->AutomationTrack(EffectCommandType::BusVolume, bus, false);
    form.SetText(note_.volume, std::format(L"{}%", std::lround(TrackValueAt(track, display, at.timing, 1) * 100)));
    ShowTyped(lent);
}

TaikoEditorNotePanel::Draft TaikoEditorNotePanel::TypedDraft(const IEditorModeForm &form)
{
    Draft draft = inspector_.Form();
    for (const auto &[id, value] : {std::pair{note_.startMeasure, &Draft::startMeasure},
                                    std::pair{note_.startBeat, &Draft::startBeat},
                                    std::pair{note_.endMeasure, &Draft::endMeasure},
                                    std::pair{note_.endBeat, &Draft::endBeat}, std::pair{note_.hits, &Draft::hitCount},
                                    std::pair{note_.tick, &Draft::tickDivision},
                                    std::pair{note_.hitSound, &Draft::hitSound}})
        if (form.Holds(id))
            draft.*value = form.Typed(id);
    return draft;
}

void TaikoEditorNotePanel::ShowTyped(const Lent &lent)
{
    const Draft draft = TypedDraft(*lent.form);
    const auto &timeline = lent.state->Document().Timeline();
    const auto time = [&](const std::optional<MusicalPosition> &position) {
        // A typed position may be too fine for the chart's fractions or lie off the clock.
        if (!position || timeline.CheckPosition(*position))
            return std::wstring(display_text::NoValue);
        const double milliseconds = static_cast<double>(timeline.Compile(*position).count()) / 1000.0;
        return std::vformat(lent.catalog->Get("Result.millisecondsFormat"), std::make_wformat_args(milliseconds));
    };
    const auto begin = TypedPosition(draft.startMeasure, draft.startBeat);
    const auto end = TypedPosition(draft.endMeasure, draft.endBeat);
    lent.form->SetText(note_.startTime, time(begin));
    lent.form->SetText(note_.endTime, time(end));
    const bool spans = begin && end && *begin < *end;
    const auto automatic = spans ? AutoHitCount(timeline, *begin, *end) : std::nullopt;
    lent.form->SetPlaceholder(note_.hits, automatic ? std::to_wstring(*automatic) : L"");
    lent.form->SetLit(note_.autoHits, draft.hitCount.empty());
    std::wstring ticks;
    if (const auto division = TypedCount(draft.tickDivision); division && spans)
    {
        // A span whose ticks cannot be computed shows none.
        const auto result = timeline.TryCountSubdivisions(*begin, *end, *division);
        if (const auto *counted = std::get_if<std::size_t>(&result))
        {
            auto count = *counted;
            // A buzz's head is no tick of its body.
            const Tool *tool = Find(draft.tool);
            if (tool != nullptr && tool->note == TaikoNoteType::Buzz && count != 0)
                --count;
            ticks = std::wstring(display_text::Times) + std::to_wstring(count);
        }
    }
    lent.form->SetText(note_.ticks, ticks);
    const bool changed = draft != inspector_.Original();
    lent.form->SetEnabled(note_.revert, changed);
    lent.form->SetEnabled(note_.apply, changed);
}

std::string TaikoEditorNotePanel::StepHits(const Lent &lent, const std::string &value, const int by)
{
    const Draft draft = TypedDraft(*lent.form);
    const auto begin = TypedPosition(draft.startMeasure, draft.startBeat);
    const auto end = TypedPosition(draft.endMeasure, draft.endBeat);
    const bool spans = begin && end && *begin < *end;
    const auto counted = spans ? AutoHitCount(lent.state->Document().Timeline(), *begin, *end) : std::nullopt;
    const std::size_t automatic = counted.value_or(1);
    const auto from = static_cast<int>(std::min<std::size_t>(TypedCount(value).value_or(automatic), MaximumNoteCount));
    return std::to_string(std::clamp(from + by, 1, MaximumNoteCount));
}

void TaikoEditorNotePanel::Apply(const Lent &lent)
{
    // The document's change shows the panel again; a refusal keeps the draft and says why.
    lent.state->ReportRefusal(inspector_.Apply(*lent.state));
}

void TaikoEditorNotePanel::DeclareCounts(const Lent &lent, const Rect body, const Shape &shape)
{
    counts_ = {};
    const auto text = TaikoEditor(*lent.catalog);
    float y = body.y;
    const auto next = [&](const std::wstring_view caption) {
        const Row row = RowAt(body, y);
        static_cast<void>(Caption(lent, row, caption));
        y += RowHeight;
        return Value(lent, {row.cell.x, row.caption.y, row.cell.width, RowHeight}, TextAlignment::Leading);
    };
    counts_.total = next(lent.catalog->Get("Editor.channelNotes"));
    y += Gap;
    const float column = (body.width - CountColumnGap) * .5F;
    for (std::size_t i = 0; i < Tools.size(); ++i)
    {
        const bool present = shape.present[i];
        const Rect row{body.x + (column + CountColumnGap) * static_cast<float>(i % 2),
                       y + CountRowHeight * static_cast<float>(i / 2), column, CountRowHeight};
        static_cast<void>(lent.form->Label(row, std::wstring(text.toolVariants[i]),
                                          CaptionLook(Present(theme::InkSoft, present))));
        counts_.kinds[i] = lent.form->Label(
            row, L"", {ValueSize, Present(theme::Ink, present), ValueWeight, TextAlignment::Trailing, true});
    }
    y += CountRowHeight * static_cast<float>((Tools.size() + 1) / 2) + Gap;
    if (shape.what != What::Chart)
        return;
    counts_.length = next(lent.catalog->Get("MusicSelect.durationLabel"));
    counts_.bpm = next(lent.catalog->Get("Editor.bpm"));
}

void TaikoEditorNotePanel::ShowCounts(const Lent &lent, const KindCounts &counts)
{
    std::size_t total = 0;
    for (std::size_t i = 0; i < counts.size(); ++i)
    {
        lent.form->SetText(counts_.kinds[i], std::to_wstring(counts[i]));
        total += counts[i];
    }
    // Notes of an ID no tool makes are in the total and in no kind.
    const auto &ids = lent.state->SelectedNoteIds();
    if (ids.empty())
        total = lent.state->Document().HeadCount();
    lent.form->SetText(counts_.total, std::to_wstring(total));
    lent.form->SetText(counts_.length, editor_nodes::TimeText(lent.state->TimelineRangeMilliseconds().second));
    const auto [slowest, fastest] = lent.state->Document().Timeline().BpmRange();
    const std::wstring low = editor_nodes::NumberText(slowest), high = editor_nodes::NumberText(fastest);
    lent.form->SetText(counts_.bpm, low == high ? low : low + std::wstring(display_text::Range) + high);
}

#include "EffectChannel.h"
#include <algorithm>
#include <format>
using namespace PhantomCore;

using namespace editor_ui;
namespace theme = ui_colors::theme;

namespace
{
    std::wstring PositionCell(MusicalPosition position)
    {
        return std::format(L"{} · {}", position.measure + 1, Wide(Fraction(position.fraction)));
    }
    std::wstring Decimal(double value)
    {
        return std::format(L"{:g}", value);
    }
    std::wstring ExcludeLabel(const std::vector<std::size_t> &divisions)
    {
        std::wstring text;
        for (const auto division : divisions)
            text += L" 1/" + std::to_wstring(division * 4);
        return text;
    }
} // namespace

std::vector<EditorEffectSelection> EffectChannel::Kinds() const
{
    std::vector<EditorEffectSelection> kinds;
    for (const auto &candidate : EditorEffectDefinitions)
        if (ChannelOf(candidate.type) == channel_)
            kinds.emplace_back(candidate.type);
    return kinds;
}

bool EffectChannel::Holds(const EditorEffectSelection &selection) const
{
    const auto *type = std::get_if<EffectCommandType>(&selection);
    return type && ChannelOf(*type) == channel_;
}

bool EffectChannel::Lists(std::size_t row) const
{
    const auto &effects = state_.Document().Effects();
    return row < effects.commands.size() && ChannelOf(effects.commands[row].type) == channel_;
}

std::wstring EffectChannel::KindCell(const EffectCommand &command) const
{
    // A command is never a hit sound target, so no sound choice names it.
    return EffectLabel(command.type, {});
}

std::wstring EffectChannel::EffectLabel(const EditorEffectSelection &selection,
                                        const std::span<const EditorSoundChoice> choices) const
{
    if (const auto *type = std::get_if<EffectCommandType>(&selection))
    {
        if (*type == EffectCommandType::Highlight)
            return std::wstring(Texts().effectTypes[4]);
        const auto definition = std::ranges::find(EditorEffectDefinitions, *type, &EditorEffectDefinition::type);
        return definition == EditorEffectDefinitions.end() ? std::to_wstring(static_cast<int>(*type))
                                                           : std::wstring(Texts().effectTypes[definition->labelIndex]);
    }
    const int key = std::get<EditorHitSoundTarget>(selection).keyType;
    for (const auto &choice : choices)
        if (choice.keyType == key)
            return choice.effectLabel;
    return std::to_wstring(key);
}

void EffectChannel::SelectEffectRow(const EditorActionContext &context, std::size_t row)
{
    auto &state = context.state;
    if (state.ReportRefusal(state.SelectListRow(row, context.view.ToggleSelection(), context.view.RangeSelection())))
        return;
    auto draft = state.effectForm;
    draft.Load(state.Document().Effects(), row);
    if (const auto *sound = std::get_if<EditorHitSoundTarget>(&draft.selection))
    {
        const auto choices = state.Mode().SoundChoices(context.texts);
        if (std::ranges::find(choices, sound->keyType, &EditorSoundChoice::keyType) == choices.end())
        {
            // The row stays selected; the form keeps what it had.
            state.SetStatus("This sound target is not supported by the selected editor mode.");
            return;
        }
    }
    state.effectForm = std::move(draft);
    state.RequestRebuild();
}

// What the form under the list shows for the selected kind; the list gets the panel height the form leaves.
struct EffectChannel::FormShape
{
    const EffectCommandType *type{};
    const EditorEffectDefinition *definition{};
    bool sound{}, editable{}, toggle{}, area{}, exclude{}, targets{}, typeSelector{};
    [[nodiscard]] float Height() const noexcept
    {
        float height = ActionHeight + 18 + 54;
        height += typeSelector ? 36 : 0;
        height += targets ? 36 : 0;
        height += definition && definition->area ? 32 : 0;
        height += area ? 54 + 36 : 0;
        height += exclude ? 58 : 0;
        return height;
    }
};

EffectChannel::FormShape EffectChannel::ShapeOf(const std::vector<EditorEffectSelection> &types) const
{
    const auto &draft = state_.effectForm;
    FormShape shape;
    shape.type = std::get_if<EffectCommandType>(&draft.selection);
    shape.sound = std::holds_alternative<EditorHitSoundTarget>(draft.selection);
    shape.definition = shape.type ? FindEffectDefinition(*shape.type) : nullptr;
    // A command kind edits through its definition; a hit sound target needs none.
    shape.editable = Holds(draft.selection) && (shape.sound || shape.definition);
    shape.toggle = shape.definition && shape.definition->value == EditorEffectValue::Toggle;
    shape.area = !draft.endMeasure.empty() || !draft.endFraction.empty();
    shape.exclude = shape.toggle && *shape.type == EffectCommandType::SyncopationZone && draft.beginValue == "1";
    shape.targets = ChoosesBus();
    // Hit sounds always name the target, even for a mode with a single sound choice.
    shape.typeSelector = types.size() > 1 || shape.sound;
    return shape;
}

void EffectChannel::DrawPanel(Rect body)
{
    const auto &effects = state_.Document().Effects();
    const auto total = effects.commands.size() + effects.hitSoundChanges.size();
    std::vector<std::size_t> rows;
    for (std::size_t row = 0; row < total; ++row)
        if (Lists(row))
            rows.push_back(row);

    auto &draft = state_.effectForm;
    const std::vector<EditorEffectSelection> types = Kinds();
    // A form left on another channel's type starts on this channel's first type.
    if (!Holds(draft.selection) && !types.empty())
        draft.selection = types.front();
    const auto shape = ShapeOf(types);
    const auto visibleRows = static_cast<std::size_t>(std::max(3.0F, (body.height - shape.Height() - 26) / RowHeight));
    const auto choices = state_.Mode().SoundChoices(texts_);
    const auto selected = DrawRows(body, rows, visibleRows, choices);

    float formTop = body.y + 26 + RowHeight * static_cast<float>(visibleRows) + 12;
    if (!shape.editable)
    {
        // A mode without sound choices has nothing to edit here; rows can still be deleted.
        DrawPanelActions(body, selected, [](const EditorActionContext &context) { context.state.ReportRefusal(context.state.DeleteSelection()); }, [](const EditorActionContext &) {},
                         [](const EditorActionContext &) {});
        return;
    }
    if (shape.typeSelector)
    {
        DrawTypeSelector({body.x, formTop, body.width, 30}, types, shape, choices);
        formTop += 36;
    }
    if (shape.targets)
    {
        DrawBusRow({body.x, formTop, body.width, 30});
        formTop += 36;
    }
    formTop += 18;
    DrawFormFields(body, formTop, shape);
    DrawPanelActions(body, selected, [](const EditorActionContext &context) { context.state.ReportRefusal(context.state.DeleteSelection()); },
                     [](const EditorActionContext &context) { context.state.ReportRefusal(context.state.ApplyEffect()); },
                     [](const EditorActionContext &context) { context.state.ReportRefusal(context.state.ApplyEffectRow()); });
}

std::size_t EffectChannel::DrawRows(Rect body, std::span<const std::size_t> rows, std::size_t visibleRows,
                                    const std::span<const EditorSoundChoice> choices)
{
    const auto &effects = state_.Document().Effects();
    const float positionWidth = 96, typeWidth = KindColumnWidth();
    const std::array<std::pair<std::wstring_view, float>, 3> columns{
        std::pair{texts_.Get("Editor.position"), positionWidth}, std::pair{texts_.Get(KindColumnKey()), typeWidth},
        std::pair{texts_.Get("Editor.value"), body.width - positionWidth - typeWidth}};
    DrawListHeader(body, columns);
    float y = body.y + 26;
    std::size_t selected = 0;
    for (std::size_t index = 0; index < rows.size(); ++index)
    {
        const auto row = rows[index];
        selected += state_.IsListRowSelected(row) ? 1 : 0;
        if (index < state_.ListOffset() || index >= state_.ListOffset() + visibleRows)
            continue;
        std::wstring position, label, value;
        if (row < effects.commands.size())
        {
            const auto &command = effects.commands[row];
            const auto *rowDefinition = FindEffectDefinition(command.type);
            position = PositionCell(command.position);
            label = KindCell(command);
            if (rowDefinition && rowDefinition->value == EditorEffectValue::Toggle)
                value = std::wstring(texts_.Get(command.endValue >= .5 ? "Editor.toggleOn" : "Editor.toggleOff"));
            else
                value = Decimal(command.beginValue);
            if (command.endPosition)
                value += L" → " + Decimal(command.endValue);
            if (!command.excludedDivisions.empty())
                value += L" −" + ExcludeLabel(command.excludedDivisions);
        }
        else
        {
            const auto &change = effects.hitSoundChanges[row - effects.commands.size()];
            position = PositionCell(change.position);
            const auto found = std::ranges::find(choices, change.keyType, &EditorSoundChoice::keyType);
            label = found == choices.end() ? std::to_wstring(change.keyType) : found->effectLabel;
            value = Wide(change.soundIndex);
        }
        const std::array<std::pair<std::wstring, float>, 3> cells{
            std::pair{position, positionWidth}, std::pair{label, typeWidth},
            std::pair{value, body.width - positionWidth - typeWidth}};
        DrawListRow({body.x, y, body.width, RowHeight}, cells, state_.IsListRowSelected(row),
                    state_.ListAnchor() == row, [row](const EditorActionContext &context) { SelectEffectRow(context, row); });
        y += RowHeight;
    }
    if (rows.empty())
        Label({body.x + 8, y, body.width, RowHeight}, L"—", {15, theme::Caption});
    return selected;
}

void EffectChannel::DrawTypeSelector(Rect row, const std::vector<EditorEffectSelection> &types, const FormShape &shape,
                                     const std::span<const EditorSoundChoice> choices)
{
    const auto &draft = state_.effectForm;
    std::vector<std::wstring> names;
    std::size_t current = 0;
    for (std::size_t i = 0; i < types.size(); ++i)
    {
        names.push_back(EffectLabel(types[i], choices));
        if (types[i].index() == draft.selection.index())
        {
            const auto *candidate = std::get_if<EffectCommandType>(&types[i]);
            const bool same = candidate ? *candidate == *shape.type
                                        : std::get<EditorHitSoundTarget>(types[i]).keyType ==
                                              std::get<EditorHitSoundTarget>(draft.selection).keyType;
            current = same ? i : current;
        }
    }
    Segmented(row, names, current, [types](const EditorActionContext &context, std::size_t i) {
        SelectEffectType(context.state, types[i]);
    });
}

void EffectChannel::DrawFormFields(Rect body, float formTop, const FormShape &shape)
{
    const auto &text = Texts();
    auto &draft = state_.effectForm;
    const float third = (body.width - 16) / 3;
    // Measure and beat give up room for the current-position button; the value column stays put.
    const float position = third - (PositionButtonWidth + 8) * .5F;
    Field({body.x, formTop, position, 32}, text.startMeasure, draft.startMeasure);
    Field({body.x + position + 8, formTop, position, 32}, text.startBeat, draft.startFraction);
    CursorPositionButton({body.x + (position + 8) * 2, formTop, PositionButtonWidth, 32}, draft.startMeasure,
                         &draft.startFraction);
    if (shape.toggle)
    {
        const std::array<std::wstring, 2> states{std::wstring(texts_.Get("Editor.toggleOn")),
                                                 std::wstring(texts_.Get("Editor.toggleOff"))};
        Segmented({body.x + (third + 8) * 2, formTop, third, 32}, states, draft.beginValue == "1" ? 0 : 1,
                  [](const EditorActionContext &context, std::size_t i) {
                      auto &form = context.state.effectForm;
                      form.beginValue = form.endValue = i == 0 ? "1" : "0";
                      context.state.RequestRebuild();
                  });
    }
    else
        Field({body.x + (third + 8) * 2, formTop, third, 32}, shape.sound ? text.hitSoundIndex : text.startValue,
              draft.beginValue);
    formTop += 54;
    if (shape.exclude)
        DrawExcludeChips({body.x, formTop, body.width, 52});
    const bool area = shape.area;
    if (shape.definition && shape.definition->area)
    {
        DrawSwitch({body.x, formTop, body.width, 28}, std::wstring(texts_.Get("Editor.area")), area, [area](const EditorActionContext &context) {
            auto &edited = context.state.effectForm;
            if (area)
            {
                edited.endMeasure.clear();
                edited.endFraction.clear();
            }
            else
            {
                edited.endMeasure = std::to_string(Integer(edited.startMeasure) + 1);
                edited.endFraction = "0/1";
            }
            context.state.RequestRebuild();
        });
        formTop += 32;
    }
    if (!area)
        return;
    // The end of an Area: its position and value, and the curve between the two.
    formTop += 18;
    Field({body.x, formTop, position, 32}, text.endMeasureOptional, draft.endMeasure);
    Field({body.x + position + 8, formTop, position, 32}, text.endBeatOptional, draft.endFraction);
    CursorPositionButton({body.x + (position + 8) * 2, formTop, PositionButtonWidth, 32}, draft.endMeasure,
                         &draft.endFraction);
    Field({body.x + (third + 8) * 2, formTop, third, 32}, text.endValue, draft.endValue);
    formTop += 40;
    DrawCurveRow({body.x, formTop, body.width, 30});
}

void EffectChannel::SelectEffectType(EditorWorkspace &state, const EditorEffectSelection &selection)
{
    auto &draft = state.effectForm;
    draft.selection = selection;
    // Each kind keeps its own target convention.
    if (const auto *type = std::get_if<EffectCommandType>(&selection))
    {
        if (*type == EffectCommandType::BusVolume)
            draft.audioBus = "HitSound";
        else if (const auto *definition = FindEffectDefinition(*type); definition && definition->hasAudioBus)
            draft.audioBus = "Music";
        if (const auto *definition = FindEffectDefinition(*type); definition && !definition->area)
        {
            draft.endMeasure.clear();
            draft.endFraction.clear();
        }
        if (const auto *definition = FindEffectDefinition(*type); definition && definition->value == EditorEffectValue::Toggle)
            draft.beginValue = draft.endValue = draft.beginValue == "0" ? "0" : "1";
    }
    state.RequestRebuild();
}

void EffectChannel::DrawExcludeChips(Rect row)
{
    // Syncopation On: notes exactly on a ticked grid keep their normal windows.
    auto &draft = state_.effectForm;
    std::vector<std::size_t> divisions;
    for (std::size_t start = 0; start < draft.excluded.size();)
    {
        const auto end = std::min(draft.excluded.find('|', start), draft.excluded.size());
        // Parts that are not integers (yet) are left out.
        if (const auto division = TryInteger(draft.excluded.substr(start, end - start)))
            divisions.push_back(static_cast<std::size_t>(*division));
        start = end + 1;
    }
    Label({row.x, row.y - 2, row.width, 16}, std::wstring(texts_.Get("Editor.excludeHelp")),
          {11, theme::Caption, TextAlignment::Leading, 600});
    float x = row.x;
    for (const auto division : ExcludePresets)
    {
        const bool on = std::ranges::find(divisions, division) != divisions.end();
        const Rect chip{x, row.y + 18, 44, 28};
        Box(chip, on ? ui_colors::Rgb(0xA640E6) : Color{1, 1, 1, .8F});
        Label(chip, L"1/" + std::to_wstring(division * 4), {13, on ? White : theme::InkSoft, TextAlignment::Center, 800, true});
        Control(chip, [division, divisions](const EditorActionContext &context) {
            auto next = divisions;
            if (const auto found = std::ranges::find(next, division); found != next.end())
                next.erase(found);
            else
                next.push_back(division);
            std::string joined;
            for (const auto value : next)
                joined += (joined.empty() ? "" : "|") + std::to_string(value);
            context.state.effectForm.excluded = std::move(joined);
            context.state.RequestRebuild();
        });
        x += 48;
    }
    // Other divisors as quarter note ÷ n, separated by |.
    const Rect custom{x, row.y + 18, row.x + row.width - x, 28};
    InputField(custom, std::wstring(texts_.Get("Editor.exclude")), Wide(state_.effectForm.excluded),
               [](const EditorActionContext &context, const std::string &typed) -> std::optional<std::string> {
                   context.state.effectForm.excluded = typed;
                   context.state.RequestRebuild();
                   return std::nullopt;
               },
               true, false);
}

void EffectChannel::DrawCurveRow(Rect row)
{
    // Built-in curves and the YME's own [Interpolation] names; Curves… edits the table.
    auto &draft = state_.effectForm;
    std::vector<std::pair<AutomationCurve, std::string>> curves{
        {AutomationCurve::Linear, {}}, {AutomationCurve::Exponential, {}}, {AutomationCurve::Harmonic, {}}};
    for (const auto &[name, expression] : state_.Document().Effects().interpolations)
        curves.emplace_back(AutomationCurve::Expression, name);
    const auto current = std::ranges::find_if(curves, [&](const auto &curve) {
        return curve.first == draft.curve && (curve.first != AutomationCurve::Expression || curve.second == draft.curveName);
    });
    const auto &text = Texts();
    const std::wstring name = current == curves.end() || current->first == AutomationCurve::Expression
                            ? Wide(draft.curveName)
                            : std::wstring(text.curves[static_cast<std::size_t>(current - curves.begin())]);
    const float buttonWidth = 84;
    Label({row.x, row.y, 44, row.height}, std::wstring(texts_.Get("Editor.curve")), {12, theme::Caption, TextAlignment::Leading, 700});
    // The click runs after this frame's list is gone: capture the next index, never an iterator into it.
    const auto next = current == curves.end() ? 0 : static_cast<std::size_t>(current - curves.begin() + 1) % curves.size();
    Button({row.x + 48, row.y, row.width - 48 - buttonWidth - 8, row.height}, name, [choice = curves[next]](const EditorActionContext &context) {
        context.state.effectForm.curve = choice.first;
        context.state.effectForm.curveName = choice.second;
        context.state.RequestRebuild();
    });
    Button({row.x + row.width - buttonWidth, row.y, buttonWidth, row.height}, std::wstring(texts_.Get("Editor.curvesButton")),
           [](const EditorActionContext &context) { context.view.OpenCurves(); });
}

#include "EffectChannel.h"
#include "../../EditorChangeMarks.h"
#include "../../EditorNodes.h"
#include "Presentation/DisplayText.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <format>
#include <utility>
using namespace PhantomCore;

using namespace editor_ui;

namespace
{
    std::wstring PositionCell(MusicalPosition position)
    {
        return std::format(L"{} · {}", position.measure + 1, utf8::ToWideLossy(Fraction(position.fraction)));
    }
    std::wstring Decimal(double value)
    {
        return std::format(L"{:g}", value);
    }
    std::wstring ExcludeLabel(const std::span<const std::size_t> divisions)
    {
        std::wstring text;
        for (const auto division : divisions)
            text += L" 1/" + std::to_wstring(division * 4);
        return text;
    }
    // The divisors of the draft's Exclude text. Parts that are not integers (yet) are left out.
    std::vector<std::size_t> TypedDivisions(const std::string &excluded)
    {
        std::vector<std::size_t> divisions;
        for (std::size_t start = 0; start < excluded.size();)
        {
            const auto end = std::min(excluded.find('|', start), excluded.size());
            if (const auto division = TryInteger(excluded.substr(start, end - start)))
                divisions.push_back(static_cast<std::size_t>(*division));
            start = end + 1;
        }
        return divisions;
    }
    void TogglePreset(EditorWorkspace &state, const std::size_t division)
    {
        auto divisions = TypedDivisions(state.EffectForm().excluded);
        if (const auto found = std::ranges::find(divisions, division); found != divisions.end())
            divisions.erase(found);
        else
            divisions.push_back(division);
        std::string joined;
        for (const auto value : divisions)
            joined += (joined.empty() ? "" : "|") + std::to_string(value);
        state.EditEffectForm([&joined](auto &form) { form.excluded = std::move(joined); });
    }
    // A field of the draft: what is typed goes into it as it is; Add and Apply check it.
    EditorFieldCommit Draft(std::string EditorEffectForm::*const member)
    {
        return [member](const EditorActionContext &context, const std::string &typed) -> std::optional<EditorMessage>
        {
            context.state.EditEffectForm([&](auto &form) { form.*member = typed; });
            return std::nullopt;
        };
    }
    // Turning the Area on ends it a measure after its start; a start that is not a number says so.
    void ToggleArea(const EditorActionContext &context, const bool on)
    {
        const auto start = ParseInteger(context.state.EffectForm().startMeasure);
        const auto *const refused = std::get_if<EditorMessage>(&start);
        if (on && refused != nullptr)
        {
            context.state.SetStatus(*refused);
            // The switch shows the draft again, which has no Area.
            context.state.EditEffectForm([](auto &) {});
            return;
        }
        context.state.EditEffectForm([&](auto &form) {
            form.endMeasure = on ? std::to_string(std::get<std::int64_t>(start) + 1) : std::string{};
            form.endFraction = on ? "0/1" : "";
        });
    }
    // The built-in curves and the YME's own [Interpolation] names, in the order the curve button steps through.
    std::vector<CommandCurve> Curves(const EffectDocument &effects)
    {
        std::vector<CommandCurve> curves{AutomationCurve::Linear, AutomationCurve::Exponential,
                                         AutomationCurve::Harmonic};
        for (const auto &[name, expression] : effects.interpolations)
            curves.emplace_back(NamedCurve{name, nullptr});
        return curves;
    }
    void StepCurve(const EditorActionContext &context)
    {
        auto curves = Curves(context.state.Document().Effects());
        const auto &draft = context.state.EffectForm().curve;
        const auto current = std::ranges::find_if(curves, [&](const auto &curve) { return SameCurve(curve, draft); });
        const auto next =
            current == curves.end() ? 0 : static_cast<std::size_t>(current - curves.begin() + 1) % curves.size();
        context.state.EditEffectForm([&](auto &form) { form.curve = std::move(curves[next]); });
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
    const auto &effects = state_->Document().Effects();
    return row < effects.commands.size() && ChannelOf(effects.commands[row].Type()) == channel_;
}

std::wstring EffectChannel::KindCell(const EffectCommand &command) const
{
    // A command is never a hit sound target, so no sound choice names it.
    return EffectLabel(command.Type(), {});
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

void EffectChannel::LoadRow(EditorWorkspace &state, const std::size_t row) const
{
    auto draft = state.EffectForm();
    if (auto refused = draft.Load(state.Document().Effects(), row))
    {
        state.SetStatus(std::move(*refused));
        return;
    }
    if (const auto *sound = std::get_if<EditorHitSoundTarget>(&draft.selection))
    {
        const auto choices = state.Mode().SoundChoices(*texts_);
        if (std::ranges::find(choices, sound->keyType, &EditorSoundChoice::keyType) == choices.end())
        {
            // The row stays selected; the form keeps what it had.
            state.SetStatus(EditorMessage::Keyed("Editor.errors.soundTargetUnsupported"));
            return;
        }
    }
    state.EditEffectForm([&draft](auto &form) { form = std::move(draft); });
}

void EffectChannel::SelectEffectType(EditorWorkspace &state, const EditorEffectSelection &selection)
{
    state.EditEffectForm([&selection](auto &draft) {
        draft.selection = selection;
        // Each kind keeps its own target convention.
        const auto *const type = std::get_if<EffectCommandType>(&selection);
        if (type == nullptr)
            return;
        const auto *const definition = FindEffectDefinition(*type);
        if (*type == EffectCommandType::BusVolume)
            draft.audioBus = "HitSound";
        else if (definition && definition->hasAudioBus)
            draft.audioBus = "Music";
        if (definition && !definition->area)
        {
            draft.endMeasure.clear();
            draft.endFraction.clear();
        }
        if (definition && definition->value == EditorEffectValue::Toggle)
            draft.beginValue = draft.endValue = draft.beginValue == "0" ? "0" : "1";
    });
}

std::vector<std::size_t> EffectChannel::ListedRows() const
{
    const auto &effects = state_->Document().Effects();
    const auto total = effects.commands.size() + effects.hitSoundChanges.size();
    std::vector<std::size_t> rows;
    for (std::size_t row = 0; row < total; ++row)
        if (Lists(row))
            rows.push_back(row);
    return rows;
}

std::vector<ComposeChannel::ListEntry> EffectChannel::BuildEntries() const
{
    const auto &effects = state_->Document().Effects();
    const auto &looks = view_->Theme().Compose();
    const auto choices = state_->Mode().SoundChoices(*texts_);
    // Changes of one kind share a number: a type with its bus, or a hit sound's key.
    constexpr std::array<std::string_view, 5> Buses{"", "HitSound", "TickSound", "UserInputFeedback", "Music"};
    constexpr std::size_t KindsPerType = Buses.size() + 1, HitSoundKinds = 1024;
    std::vector<ListEntry> entries;
    for (const std::size_t row : ListedRows())
    {
        if (row >= effects.commands.size())
        {
            const auto &change = effects.hitSoundChanges[row - effects.commands.size()];
            entries.push_back({row, change.position, HitSoundKinds + static_cast<std::size_t>(change.keyType),
                               HitSoundColor(change.keyType, choices, looks)});
            continue;
        }
        const auto &command = effects.commands[row];
        const std::size_t bus =
            static_cast<std::size_t>(std::ranges::find(Buses, EffectTarget(command)) - Buses.begin());
        entries.push_back({row, command.position, static_cast<std::size_t>(command.Type()) * KindsPerType + bus,
                           EffectColor(command, looks)});
    }
    const auto &timeline = state_->Document().Timeline();
    for (auto &entry : entries)
        entry.time = timeline.Compile(entry.at);
    SortByTime(entries);
    return entries;
}

ComposeChannel::ListCells EffectChannel::ReadRow(const std::size_t row,
                                                 const std::span<const EditorSoundChoice> choices) const
{
    const auto &effects = state_->Document().Effects();
    if (row >= effects.commands.size())
    {
        const auto &change = effects.hitSoundChanges[row - effects.commands.size()];
        return {PositionCell(change.position), EffectLabel(EditorHitSoundTarget{change.keyType}, choices),
                utf8::ToWideLossy(change.soundIndex)};
    }
    const auto &command = effects.commands[row];
    const auto *const definition = FindEffectDefinition(command.Type());
    ListCells item{PositionCell(command.position), KindCell(command), Decimal(command.beginValue)};
    if (definition && definition->value == EditorEffectValue::Toggle)
        item.value = std::wstring(texts_->Get(command.endValue >= .5 ? "Editor.toggleOn" : "Editor.toggleOff"));
    if (command.endPosition)
        item.value += L" → " + Decimal(command.endValue);
    if (const auto excluded = ExcludedDivisions(command); !excluded.empty())
        item.value += L" −" + ExcludeLabel(excluded);
    return item;
}

void EffectChannel::DrawList(const Rect list)
{
    const auto choices = state_->Mode().SoundChoices(*texts_);
    DrawRows(list, Entries(), [&](const ListEntry &entry) { return ReadRow(entry.row, choices); });
}

EditorEffectSelection EffectChannel::AddKind() const
{
    const auto &selection = state_->EffectForm().selection;
    return Holds(selection) ? selection : Kinds().front();
}

std::string EffectChannel::StartValue(const EditorEffectSelection &kind, const std::string &bus,
                                      const MusicalPosition position) const
{
    const auto *const type = std::get_if<EffectCommandType>(&kind);
    const auto *const definition = type != nullptr ? FindEffectDefinition(*type) : nullptr;
    if (definition == nullptr)
        return EditorEffectForm{}.beginValue;
    const auto time = state_->Document().Timeline().Compile(position);
    const double now = AutomationValueAt(*type, bus, definition->neutral, time);
    if (definition->value == EditorEffectValue::Toggle)
        return now >= .5 ? "0" : "1";
    return utf8::ToUtf8Lossy(editor_nodes::NumberText(now));
}

void EffectChannel::AddAtCursor(const EditorActionContext &context)
{
    MusicalPosition position;
    if (!context.state.ReportRefusal(Assign(position, context.state.CursorGridPosition())))
        AddAt(context, position);
}

void EffectChannel::AddAt(const EditorActionContext &context, const MusicalPosition position)
{
    auto &state = context.state;
    if (Kinds().empty())
        return;
    // A grid position may lie off the clock or be too fine for the chart's fractions.
    if (state.ReportRefusal(EditorMessage::From(state.Document().Timeline().CheckPosition(position))))
        return;
    const EditorEffectSelection kind = AddKind();
    const auto *const type = std::get_if<EffectCommandType>(&kind);
    const auto *const definition = type != nullptr ? FindEffectDefinition(*type) : nullptr;
    // The draft's bus when the draft is of this row; another row's says nothing here.
    std::string bus;
    if (definition != nullptr && definition->hasAudioBus)
    {
        if (Holds(state.EffectForm().selection))
            bus = state.EffectForm().audioBus;
        if (bus.empty())
            bus = *type == EffectCommandType::BusVolume ? "HitSound" : "Music";
    }
    const std::string value = StartValue(kind, bus, position);
    state.EditEffectForm([&](auto &form) {
        form.selection = kind;
        form.audioBus = bus;
        form.startMeasure = std::to_string(position.measure + 1);
        form.startFraction = Fraction(position.fraction);
        form.beginValue = form.endValue = value;
        form.endMeasure.clear();
        form.endFraction.clear();
        form.excluded.clear();
    });
    if (!state.ReportRefusal(state.ApplyEffect()))
        SelectWritten(state);
}

void EffectChannel::SelectWritten(EditorWorkspace &state) const
{
    // The change the draft wrote: of its kind and bus at its position.
    const auto &draft = state.EffectForm();
    const auto typed = ParsePosition(draft.startMeasure, draft.startFraction);
    const auto *const position = std::get_if<MusicalPosition>(&typed);
    if (position == nullptr)
        return;
    const auto &effects = state.Document().Effects();
    std::optional<std::size_t> written;
    const auto *const type = std::get_if<EffectCommandType>(&draft.selection);
    const auto *const definition = type != nullptr ? FindEffectDefinition(*type) : nullptr;
    const std::string_view bus = definition != nullptr && definition->hasAudioBus ? draft.audioBus : std::string_view{};
    for (std::size_t row = 0; type != nullptr && row < effects.commands.size(); ++row)
    {
        const auto &command = effects.commands[row];
        const bool same = command.Type() == *type && command.position == *position;
        if (same && EffectBus(command.kind).value_or(std::string_view{}) == bus)
            written = row;
    }
    const auto *const sound = std::get_if<EditorHitSoundTarget>(&draft.selection);
    for (std::size_t i = 0; sound != nullptr && i < effects.hitSoundChanges.size(); ++i)
    {
        const auto &change = effects.hitSoundChanges[i];
        if (change.keyType == sound->keyType && change.position == *position)
            written = effects.commands.size() + i;
    }
    if (!written)
        return;
    state.OpenPanel(channel_);
    if (!state.ReportRefusal(state.SelectListRow(*written, false, false)))
        LoadRow(state, *written);
}

EffectChannel::PanelShape EffectChannel::ShapeOf(const std::vector<EditorEffectSelection> &kinds) const
{
    const auto &draft = state_->EffectForm();
    const auto *const type = std::get_if<EffectCommandType>(&draft.selection);
    const auto *const definition = type != nullptr ? FindEffectDefinition(*type) : nullptr;
    PanelShape shape;
    shape.texts = texts_->Revision();
    shape.kinds = kinds.size();
    shape.sound = std::holds_alternative<EditorHitSoundTarget>(draft.selection);
    // A command kind edits through its definition; a hit sound target needs none.
    shape.editable = Holds(draft.selection) && (shape.sound || definition != nullptr);
    if (definition == nullptr)
        return shape;
    shape.toggle = definition->value == EditorEffectValue::Toggle;
    shape.exclude = shape.toggle && *type == EffectCommandType::SyncopationZone && draft.beginValue == "1";
    shape.areaSwitch = definition->area;
    shape.area = shape.areaSwitch && (!draft.endMeasure.empty() || !draft.endFraction.empty());
    return shape;
}

void EffectChannel::ShowPanel(EditorForm &form, const Rect body)
{
    const auto kinds = Kinds();
    // A form left on another row's kind starts on this row's first one.
    if (!Holds(state_->EffectForm().selection) && !kinds.empty())
        SelectEffectType(*state_, kinds.front());
    const PanelShape shape = ShapeOf(kinds);
    const bool declared = panel_.has_value() && form.Node(panel_->actions.apply) != nullptr;
    if (!declared || panel_->shape != shape)
    {
        form.Reset();
        panel_ = Declare(form, body, shape, kinds);
    }
    ShowValues(form, *panel_, kinds);
}

EffectChannel::Panel EffectChannel::Declare(EditorForm &form, const Rect body, const PanelShape &shape,
                                            const std::vector<EditorEffectSelection> &kinds) const
{
    Panel panel;
    panel.shape = shape;
    float y = body.y;
    if (shape.editable)
    {
        // Hit sounds always name the target, even for a mode with a single sound choice.
        if (shape.kinds > 1 || shape.sound)
        {
            const auto choices = state_->Mode().SoundChoices(*texts_);
            std::vector<std::wstring> names;
            for (const auto &kind : kinds)
                names.push_back(EffectLabel(kind, choices));
            panel.kinds = PanelChoice(form, {body.x, y, body.width, PanelRow}, std::move(names),
                                      [kinds](const EditorActionContext &context, const std::size_t index) {
                                          SelectEffectType(context.state, kinds[index]);
                                      });
            y += PanelRow + PanelGap;
        }
        panel.bus = DeclareBus(form, body, y);
        y += panel.bus ? PanelRow + PanelGap : 0;
        y = DeclareValue(form, body, y, panel);
        if (shape.exclude)
            y = DeclareExclude(form, body, y, panel);
        if (shape.area)
            DeclareArea(form, body, y, panel);
    }
    panel.actions = DeclareActions(form, body, [this](const EditorActionContext &context) {
        if (!context.state.ReportRefusal(context.state.ApplyEffectRow()))
            SelectWritten(context.state);
    });
    form.SetEnabled(panel.actions.apply, shape.editable);
    return panel;
}

float EffectChannel::DeclareValue(EditorForm &form, const Rect body, float y, Panel &panel) const
{
    const auto &text = Texts();
    PanelCaptionAt(form, body, y, std::wstring(texts_->Get("Editor.position")));
    panel.start = PanelPosition(form, PanelCell(body, y), Draft(&EditorEffectForm::startMeasure),
                                Draft(&EditorEffectForm::startFraction),
                                [](EditorWorkspace &state, const std::string &measure, const std::string &fraction) {
                                    state.EditEffectForm([&](auto &draft) {
                                        draft.startMeasure = measure;
                                        draft.startFraction = fraction;
                                    });
                                });
    y += PanelRow;
    // The value, and the Area switch at the row's end.
    constexpr float AreaWidth = 84;
    PanelCaptionAt(form, body, y, std::wstring(panel.shape.sound ? text.hitSoundIndex : text.startValue));
    Rect cell = PanelCell(body, y);
    if (panel.shape.areaSwitch)
    {
        panel.area =
            form.Switch({cell.x + cell.width - AreaWidth, y, AreaWidth, PanelRow},
                        std::wstring(texts_->Get("Editor.area")), view_->Theme().Compose().panelSwitch, ToggleArea);
        cell.width -= AreaWidth + PanelGap * 2;
    }
    if (panel.shape.toggle)
        panel.toggle = PanelChoice(form, cell,
                                   {std::wstring(texts_->Get("Editor.toggleOn")),
                                    std::wstring(texts_->Get("Editor.toggleOff"))},
                                   [](const EditorActionContext &context, const std::size_t index)
                                   {
                                       context.state.EditEffectForm([index](auto &draft) {
                                           draft.beginValue = draft.endValue = index == 0 ? "1" : "0";
                                       });
                                   });
    else
        panel.value = form.Field(cell, L"", true, Draft(&EditorEffectForm::beginValue));
    return y + PanelRow;
}

float EffectChannel::DeclareExclude(EditorForm &form, const Rect body, float y, Panel &panel) const
{
    // Syncopation On: notes exactly on a ticked grid keep their normal windows. Presets, then any other divisors
    // (quarter note ÷ n, separated by |).
    PanelCaptionAt(form, body, y, std::wstring(texts_->Get("Editor.exclude")));
    const Rect cell = PanelCell(body, y);
    constexpr float Gap = 2, Count = static_cast<float>(ExcludePresets.size());
    const float width = (cell.width - Gap * (Count - 1)) / Count;
    float x = cell.x;
    for (const auto division : ExcludePresets)
    {
        panel.presets.push_back(
            PanelButton(form, {x, cell.y, width, cell.height}, L"1/" + std::to_wstring(division * 4),
                        [division](const EditorActionContext &context) { TogglePreset(context.state, division); }));
        x += width + Gap;
    }
    y += PanelRow;
    panel.excluded = form.Field(PanelCell(body, y), L"", true, Draft(&EditorEffectForm::excluded));
    return y + PanelRow;
}

void EffectChannel::DeclareArea(EditorForm &form, const Rect body, float y, Panel &panel) const
{
    // The end of an Area: its position and value, and the curve between the two.
    PanelCaptionAt(form, body, y, std::wstring(texts_->Get("Editor.areaEnd")));
    panel.end = PanelPosition(form, PanelCell(body, y), Draft(&EditorEffectForm::endMeasure),
                              Draft(&EditorEffectForm::endFraction),
                              [](EditorWorkspace &state, const std::string &measure, const std::string &fraction) {
                                  state.EditEffectForm([&](auto &draft) {
                                      draft.endMeasure = measure;
                                      draft.endFraction = fraction;
                                  });
                              });
    y += PanelRow;
    PanelCaptionAt(form, body, y, std::wstring(Texts().endValue));
    panel.endValue = form.Field(PanelCell(body, y), L"", true, Draft(&EditorEffectForm::endValue));
    y += PanelRow;
    PanelCaptionAt(form, body, y, std::wstring(texts_->Get("Editor.curve")));
    constexpr float CurvesWidth = 72;
    const Rect cell = PanelCell(body, y);
    panel.curve = PanelButton(form, {cell.x, cell.y, cell.width - CurvesWidth - PanelGap, cell.height}, L"", StepCurve);
    static_cast<void>(PanelButton(form, {cell.x + cell.width - CurvesWidth, cell.y, CurvesWidth, cell.height},
                                  std::wstring(texts_->Get("Editor.curvesButton")),
                                  [](const EditorActionContext &context) { context.view.OpenCurves(); }));
}

void EffectChannel::ShowValues(EditorForm &form, const Panel &panel,
                               const std::vector<EditorEffectSelection> &kinds) const
{
    if (!panel.shape.editable)
        return;
    const auto &draft = state_->EffectForm();
    const auto shown = [&draft](const EditorEffectSelection &kind) {
        const auto *const target = std::get_if<EditorHitSoundTarget>(&kind);
        const auto *const chosen = std::get_if<EditorHitSoundTarget>(&draft.selection);
        if (target != nullptr && chosen != nullptr)
            return target->keyType == chosen->keyType;
        return kind.index() == draft.selection.index() && target == nullptr &&
               std::get<EffectCommandType>(kind) == std::get<EffectCommandType>(draft.selection);
    };
    if (const auto kind = std::ranges::find_if(kinds, shown); panel.kinds && kind != kinds.end())
        form.SetChosen(*panel.kinds, static_cast<std::size_t>(kind - kinds.begin()));
    if (panel.bus)
        ShowBus(form, *panel.bus);
    form.SetText(panel.start.measure, utf8::ToWideLossy(draft.startMeasure));
    form.SetText(panel.start.beat, utf8::ToWideLossy(draft.startFraction));
    if (panel.toggle)
        form.SetChosen(*panel.toggle, draft.beginValue == "1" ? 0 : 1);
    if (panel.value)
        form.SetText(*panel.value, utf8::ToWideLossy(draft.beginValue));
    if (panel.area)
        form.SetOn(*panel.area, panel.shape.area);
    if (panel.excluded)
        ShowExclude(form, panel);
    if (!panel.end)
        return;
    form.SetText(panel.end->measure, utf8::ToWideLossy(draft.endMeasure));
    form.SetText(panel.end->beat, utf8::ToWideLossy(draft.endFraction));
    form.SetText(*panel.endValue, utf8::ToWideLossy(draft.endValue));
    const auto curves = Curves(state_->Document().Effects());
    const auto *const named = std::get_if<NamedCurve>(&draft.curve);
    const auto current = std::ranges::find_if(curves, [&](const auto &curve) { return SameCurve(curve, draft.curve); });
    std::wstring name = named != nullptr ? utf8::ToWideLossy(named->name) : std::wstring{};
    if (named == nullptr && current != curves.end())
        name = Texts().curves[static_cast<std::size_t>(current - curves.begin())];
    form.SetText(*panel.curve, name);
}

void EffectChannel::ShowExclude(EditorForm &form, const Panel &panel) const
{
    const auto &looks = view_->Theme().Compose();
    const auto divisions = TypedDivisions(state_->EffectForm().excluded);
    for (std::size_t index = 0; index < panel.presets.size(); ++index)
    {
        const bool on = std::ranges::find(divisions, ExcludePresets[index]) != divisions.end();
        form.SetLook(panel.presets[index], on ? looks.excludeOn : looks.toggle);
    }
    form.SetText(*panel.excluded, utf8::ToWideLossy(state_->EffectForm().excluded));
}

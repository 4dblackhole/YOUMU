#include "Automation/InterpolationExpression.h"
#include "EditorView.h"
#include <algorithm>
#include <cmath>
#include <format>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;

namespace
{
    constexpr float DialogWidth = 760, DialogHeight = 476, ListWidth = 196, RowHeight = 38;
    constexpr std::array<std::string_view, 3> BuiltIns{"Linear", "Exponential", "Harmonic"};
    constexpr std::array<std::string_view, 3> BuiltInFormulas{"A + (B-A)·u", "A^(1-u)·B^u", "AB / ((1-u)B + uA)"};
    // Built-in curves evaluated from 1 to 2 for the preview (Exponential/Harmonic need positive ends).
    double BuiltIn(std::size_t index, double u)
    {
        constexpr double a = 1, b = 2;
        if (index == 1)
            return std::pow(a, 1 - u) * std::pow(b, u);
        if (index == 2)
            return a * b / ((1 - u) * b + u * a);
        return a + (b - a) * u;
    }
    struct Check
    {
        std::string message;
        std::optional<std::size_t> position;
    };
    std::optional<Check> Validate(const std::string &expression)
    {
        const auto parsed = InterpolationExpression::Parse(expression);
        if (const auto *issue = std::get_if<InterpolationSyntaxIssue>(&parsed))
            return Check{issue->message, issue->position};
        return std::nullopt;
    }
    bool ValidName(const std::string &name)
    {
        const bool reserved = std::ranges::find(BuiltIns, name) != BuiltIns.end();
        return !name.empty() && !reserved &&
               std::ranges::all_of(name, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
    }
} // namespace

void EditorView::OpenCurves()
{
    CurvesDraft draft;
    draft.table = state_.Document().Effects().interpolations;
    for (const auto &[name, expression] : draft.table)
        draft.origins.emplace(name, name);
    draft.selected = state_.effectForm.curve == AutomationCurve::Expression ? state_.effectForm.curveName
                       : state_.effectForm.curve == AutomationCurve::Exponential ? "Exponential"
                       : state_.effectForm.curve == AutomationCurve::Harmonic    ? "Harmonic"
                                                                                 : "Linear";
    curves_ = std::move(draft);
    state_.RequestRebuild();
}

void EditorView::CloseCurves()
{
    curves_.reset();
    state_.RequestRebuild();
}

void EditorView::ApplyCurves()
{
    // Apply runs as a click's last step, so the refusal is shown where Update shows a throw.
    for (const auto &[name, expression] : curves_->table)
        if (!ValidName(name) || Validate(expression))
        {
            state_.SetStatus("Fix the marked curve before applying.");
            return;
        }
    auto effects = state_.Document().Effects();
    effects.interpolations = curves_->table;
    // Renamed curves follow their effects; effects of a deleted curve fall back to Linear.
    for (auto &command : effects.commands)
    {
        if (command.curve != AutomationCurve::Expression)
            continue;
        const auto renamed = std::ranges::find_if(curves_->origins, [&](const auto &entry) { return entry.second == command.curveName; });
        if (renamed != curves_->origins.end())
            command.curveName = renamed->first;
        else
        {
            command.curve = AutomationCurve::Linear;
            command.curveName.clear();
        }
    }
    // A refused table keeps the dialog open with the reason in the status line.
    if (state_.ReportRefusal(state_.Replace(state_.Document().Pattern(), std::move(effects))))
        return;
    // The panel's form takes the chosen curve.
    auto &form = state_.effectForm;
    const auto builtIn = std::ranges::find(BuiltIns, curves_->selected);
    form.curve = builtIn == BuiltIns.begin()       ? AutomationCurve::Linear
                 : builtIn == BuiltIns.begin() + 1 ? AutomationCurve::Exponential
                 : builtIn == BuiltIns.begin() + 2 ? AutomationCurve::Harmonic
                                                   : AutomationCurve::Expression;
    form.curveName = builtIn == BuiltIns.end() ? curves_->selected : std::string{};
    CloseCurves();
}

void EditorView::DrawCurvesDialog()
{
    if (!curves_)
        return;
    // The scrim owns clicks outside the dialog.
    Box({0, 0, frame_.width, layout::Height}, ui_colors::Rgb(0x142F5E, .42F));
    Control({0, 0, frame_.width, layout::Height}, [](const EditorActionContext &) {});
    const Rect dialog{(frame_.width - DialogWidth) * .5F, (layout::Height - DialogHeight) * .5F, DialogWidth, DialogHeight};
    Box(dialog, theme::Surface);
    Control(dialog, [](const EditorActionContext &) {});
    Label({dialog.x + 24, dialog.y + 16, 300, 28}, std::wstring(texts_.Get("Editor.curvesTitle")),
          {18, theme::Ink, TextAlignment::Leading, 900});
    const Rect close{dialog.x + dialog.width - 44, dialog.y + 14, 32, 32};
    Icon({close.x + 7, close.y + 7, 18, 18}, L"x", theme::InkSoft);
    Control(close, [](const EditorActionContext &context) { context.view.CloseCurves(); });

    const float listTop = dialog.y + 64;
    DrawCurveList(dialog, listTop);
    // Editor: name and expression, check result, insertion chips and a preview.
    const float left = dialog.x + 24 + ListWidth + 20, editWidth = dialog.x + dialog.width - 24 - left;
    const auto builtIn = std::ranges::find(BuiltIns, curves_->selected);
    const auto entry = curves_->table.find(curves_->selected);
    CurveChoice choice;
    if (builtIn != BuiltIns.end())
        choice.builtIn = static_cast<std::size_t>(builtIn - BuiltIns.begin());
    choice.expression = choice.builtIn ? std::string(BuiltInFormulas[*choice.builtIn])
                        : entry != curves_->table.end() ? entry->second
                                                        : std::string{};
    choice.editable = !choice.builtIn && entry != curves_->table.end();
    const float top = DrawCurveEditor({left, listTop, editWidth, 0}, choice);
    DrawCurvePreview({left, top, editWidth, dialog.y + dialog.height - 72 - top}, choice);
    DrawCurveActions(dialog, choice);
}

void EditorView::DrawCurveList(Rect dialog, float listTop)
{
    // Built-ins (read-only, formula shown) then the YME's own curves.
    float y = listTop;
    Box({dialog.x + 24, y, ListWidth, 1}, theme::Rule);
    const auto row = [&](const std::string &name, std::wstring caption, bool bad) {
        const Rect r{dialog.x + 24, y, ListWidth, RowHeight};
        const bool on = curves_->selected == name;
        if (on)
        {
            Box(r, White);
            Box({r.x, r.y, 4, r.height}, theme::Brand);
        }
        Label({r.x + 12, r.y, r.width - 24, r.height}, Wide(name), {14, bad ? theme::Danger : theme::Ink, TextAlignment::Leading, 700});
        if (!caption.empty())
            Label({r.x + 12, r.y, r.width - 20, r.height}, std::move(caption), {11, theme::Caption, TextAlignment::Trailing, 600});
        Box({r.x, r.y + r.height - 1, r.width, 1}, theme::Rule);
        Control(r, [name](const EditorActionContext &context) {
            context.view.curves_->selected = name;
            context.state.RequestRebuild();
        });
        y += RowHeight;
    };
    for (std::size_t i = 0; i < BuiltIns.size(); ++i)
        row(std::string(BuiltIns[i]), {}, false);
    for (const auto &[name, expression] : curves_->table)
        row(name, {}, !ValidName(name) || Validate(expression).has_value());
    Button({dialog.x + 24, y + 6, 84, 30}, std::wstring(texts_.Get("Editor.add")), [](const EditorActionContext &context) {
        auto &curves = *context.view.curves_;
        std::string name = "Curve";
        for (int i = 1; curves.table.contains(name); ++i)
            name = "Curve" + std::to_string(i);
        curves.table.emplace(name, "From + (To - From) * u");
        curves.selected = name;
        context.state.RequestRebuild();
    });
}

float EditorView::DrawCurveEditor(Rect area, const CurveChoice &choice)
{
    const float left = area.x, editWidth = area.width;
    float top = area.y;
    const auto readOnlyField = [this](Rect field, std::wstring caption, std::wstring value) {
        Label({field.x, field.y - 20, field.width, 18}, std::move(caption), {12, theme::Caption, TextAlignment::Leading, 600});
        Box(field, ui_colors::Rgb(0xEAF1FA));
        Box({field.x, field.y + field.height - 2, field.width, 2}, ui_colors::Rgb(0xB5CFF5));
        Label({field.x + 8, field.y, field.width - 16, field.height}, std::move(value), {14, theme::Ink, TextAlignment::Leading, 600});
    };
    const Rect nameField{left, top + 20, editWidth, 32};
    const Rect expressionField{left, top + 82, editWidth, 32};
    if (choice.editable)
    {
        // A rename takes effect on Enter or leaving the field; the expression is checked as it is typed.
        InputField(nameField, std::wstring(texts_.Get("Editor.curveName")), Wide(curves_->selected),
                   [](const EditorActionContext &context, const std::string &typed) { return context.view.RenameCurve(typed); });
        InputField(expressionField, std::wstring(texts_.Get("Editor.curveExpression")), Wide(choice.expression),
                   [](const EditorActionContext &context, const std::string &typed) -> std::optional<std::string> {
                       auto &curves = *context.view.curves_;
                       curves.table[curves.selected] = typed;
                       context.state.RequestRebuild();
                       return std::nullopt;
                   },
                   false, true,
                   [](const EditorActionContext &context, const std::string &typed) {
                       auto &curves = *context.view.curves_;
                       curves.table[curves.selected] = typed;
                       context.state.RequestRebuild();
                   });
    }
    else
    {
        readOnlyField(nameField, std::wstring(texts_.Get("Editor.curveName")), Wide(curves_->selected));
        readOnlyField(expressionField, std::wstring(texts_.Get("Editor.curveExpression")), Wide(choice.expression));
    }
    top += 118;
    if (choice.builtIn)
        return top + 4;
    const auto problem = Validate(choice.expression);
    const bool nameOk = ValidName(curves_->selected);
    std::wstring status = !nameOk     ? std::wstring(texts_.Get("Editor.curveNameError"))
                          : problem   ? Wide(problem->message)
                                      : std::wstring(texts_.Get("Editor.curveValid"));
    if (problem && problem->position)
        status += texts_.Format("Editor.curvePositionFormat", *problem->position + 1);
    Label({left, top, editWidth, 18}, status, {12, nameOk && !problem ? theme::Ok : theme::Danger, TextAlignment::Leading, 700});
    // Insertion chips append at the end of the expression.
    float x = left;
    for (const std::string_view chip : {"u", "From", "To", "+", "-", "*", "/", "^", "(", ")", "Bezier(u, 0.25, 0.1, 0.25, 1)"})
    {
        const std::wstring caption = chip.size() > 6 ? L"Bezier" : Wide(std::string(chip));
        const float w = std::max(26.0F, EstimateTextWidth(caption, 12) + 14);
        Button({x, top + 22, w, 26}, caption, [chip](const EditorActionContext &context) {
            auto &curves = *context.view.curves_;
            auto &text = curves.table[curves.selected];
            text += (text.empty() || text.back() == ' ' ? "" : " ") + std::string(chip);
            context.state.RequestRebuild();
        });
        x += w + 4;
    }
    return top + 56;
}

void EditorView::DrawCurvePreview(Rect plot, const CurveChoice &choice)
{
    // From 0 to To 1 over u; the dashed diagonal is Linear.
    Box(plot, White);
    Box({plot.x, plot.y + plot.height - 1, plot.width, 1}, theme::RuleStrong);
    Box({plot.x, plot.y, 1, plot.height}, theme::RuleStrong);
    for (float t = 0; t < 1; t += .04F)
        Box({plot.x + plot.width * t, plot.y + plot.height * (1 - t) - 1, 3, 1.5F}, ui_colors::Rgb(0x1F4C99, .35F));
    std::optional<InterpolationExpression> compiled;
    if (!choice.builtIn)
        if (auto parsed = InterpolationExpression::Parse(choice.expression); std::holds_alternative<InterpolationExpression>(parsed))
            compiled.emplace(std::move(std::get<InterpolationExpression>(parsed)));
    // A point where the curve has no value (a singularity, a Bezier X out of range) leaves a gap.
    const auto sample = [&](double u) -> std::optional<double> {
        if (choice.builtIn)
            return BuiltIn(*choice.builtIn, u) - 1;
        if (!compiled)
            return std::nullopt;
        const auto value = compiled->TryEvaluate(u, 0, 1);
        if (const auto *number = std::get_if<double>(&value))
            return *number;
        return std::nullopt;
    };
    std::optional<float> previous;
    for (int i = 0; i <= 96; ++i)
    {
        const double u = i / 96.0;
        const auto value = sample(u);
        if (!value || !std::isfinite(*value))
        {
            previous.reset();
            continue;
        }
        const float x = plot.x + plot.width * static_cast<float>(u);
        const float yValue = plot.y + plot.height * (1 - static_cast<float>(std::clamp(*value, -.1, 1.1)));
        const float from = previous.value_or(yValue);
        Box({x - 1, std::min(from, yValue) - 1, plot.width / 96 + 1, std::abs(yValue - from) + 2.5F}, theme::Brand);
        previous = yValue;
    }
}

void EditorView::DrawCurveActions(Rect dialog, const CurveChoice &choice)
{
    // Delete (own curves) at the left, Cancel and Apply at the right.
    const float actions = dialog.y + dialog.height - 52;
    if (choice.editable)
        Button({dialog.x + 24, actions, 84, 32}, std::wstring(Texts().remove), [](const EditorActionContext &context) {
            auto &curves = *context.view.curves_;
            curves.table.erase(curves.selected);
            std::erase_if(curves.origins, [&curves](const auto &origin) { return origin.first == curves.selected; });
            curves.selected = "Linear";
            context.state.RequestRebuild();
        });
    Button({dialog.x + dialog.width - 24 - 96 - 8 - 96, actions, 96, 32}, std::wstring(Texts().cancel), [](const EditorActionContext &context) { context.view.CloseCurves(); });
    Button({dialog.x + dialog.width - 24 - 96, actions, 96, 32}, std::wstring(texts_.Get("Editor.applyRow")),
           [](const EditorActionContext &context) { context.view.ApplyCurves(); }, true);
}

std::optional<std::string> EditorView::RenameCurve(const std::string &name)
{
    if (name == curves_->selected)
        return std::nullopt;
    if (curves_->table.contains(name) || std::ranges::find(BuiltIns, name) != BuiltIns.end())
        return "A curve with this name already exists.";
    auto curve = curves_->table.extract(curves_->selected);
    curve.key() = name;
    curves_->table.insert(std::move(curve));
    // origins maps the current name to the name in the document, so references can follow.
    if (auto origin = curves_->origins.extract(curves_->selected))
    {
        origin.key() = name;
        curves_->origins.insert(std::move(origin));
    }
    curves_->selected = name;
    state_.RequestRebuild();
    return std::nullopt;
}

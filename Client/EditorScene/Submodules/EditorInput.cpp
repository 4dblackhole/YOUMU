#include "EditorView.h"
#include "Presentation/SceneWheel.h"
#include <shellapi.h>
#include <algorithm>
#include <format>
#include <sstream>
#include <utility>
using namespace PhantomCore;

using namespace editor_ui;

void EditorView::UpdateSliders(const UpdateContext &context)
{
    const auto &input = context.input;
    PointerInput pointer{};
    const auto mapped =
        MapScreenPointer({static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
                         {static_cast<float>(width), static_cast<float>(height)}, *canvas.Get());
    pointer.available = input.IsMouseInsideWindow() && mapped.has_value();
    pointer.position = mapped.value_or(Point{});
    pointer.leftButtonDown = input.IsMouseButtonDown(MouseButton::Left);
    pointer.leftButtonPressed = input.WasMouseButtonPressed(MouseButton::Left);
    pointer.leftButtonReleased = input.WasMouseButtonReleased(MouseButton::Left);
    sliderInput_.Process(*canvas.Get(), pointer);
    // A press on a field focuses it and places its caret; a press elsewhere blurs it.
    const KeyboardCanvas keyboardCanvas{canvas.Get(), &sliderInput_, {}};
    static_cast<void>(keyboard_.Process({&keyboardCanvas, 1}, {input.TextEvents(), textInput_}));

    bool changed = false;
    bool timeChanged = false;
    for (const auto &action : canvas.Get()->TakeActions())
    {
        if (auto rejected = fields_.ProcessAction(action, ActionContext()))
            state_.SetStatus(std::move(*rejected));
        changed |= action.source == divisionSliderNode_->Id() && action.Type() == ActionType::ValueChanged;
        timeChanged |= action.source == timelineSliderNode_->Id() && action.Type() == ActionType::ValueChanged;
    }
    // A direct-input value above 16 can share the slider's end position.
    if (pointer.leftButtonPressed && sliderInput_.CapturedNode() == divisionSliderNode_->Id())
        changed = true;
    if (pointer.leftButtonPressed && sliderInput_.CapturedNode() == timelineSliderNode_->Id())
        timeChanged = true;
    if (changed)
    {
        const float value = divisionSliderNode_->GetComponent<SliderBehaviorComponent>()->Value();
        const int division = std::clamp(1 + static_cast<int>(std::lround(value * 15)), 1, 16);
        if (state_.Score().division != division)
            if (state_.ReportRefusal(state_.SetDivision(division)))
                return;
        SyncDivisionSlider();
    }
    if (timeChanged)
    {
        const auto [begin, end] = state_.TimelineRangeMilliseconds();
        const float value = timelineSliderNode_->GetComponent<SliderBehaviorComponent>()->Value();
        state_.ReportRefusal(state_.Seek(std::round(std::lerp(begin, end, static_cast<double>(value)))));
    }
}

EditorMenuInputResult EditorView::UpdateMenu(const InputState &input)
{
    EditorMenuInput menu;
    if (input.IsMouseInsideWindow())
        menu.pointer = MapScreenPointer(
            {static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
            {static_cast<float>(width), static_cast<float>(height)}, *canvas.Get());
    menu.leftPressed = input.WasMouseButtonPressed(MouseButton::Left);
    menu.rightPressed = input.WasMouseButtonPressed(MouseButton::Right);
    const bool alt = input.IsKeyDown(VK_LMENU) || input.IsKeyDown(VK_RMENU);
    const bool control = input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    const bool shift = input.IsKeyDown(VK_LSHIFT) || input.IsKeyDown(VK_RSHIFT);
    menu.toggle = input.WasKeyPressed(VK_F10) || (alt && input.WasKeyPressed('F'));
    menu.toggleEdit = alt && input.WasKeyPressed('E');
    menu.accept = input.WasKeyPressed(VK_RETURN);
    menu.dismiss = input.WasKeyPressed(VK_ESCAPE);
    menu.selectStep = input.WasKeyPressed(VK_DOWN) ? 1 : input.WasKeyPressed(VK_UP) ? -1 : 0;
    menu.switchStep = input.WasKeyPressed(VK_RIGHT) ? 1 : input.WasKeyPressed(VK_LEFT) ? -1 : 0;
    if (control)
    {
        if (input.WasKeyPressed('S')) menu.shortcutAction = EditorMenuAction::Save;
        else if (input.WasKeyPressed('Z')) menu.shortcutAction = shift ? EditorMenuAction::Redo : EditorMenuAction::Undo;
        else if (input.WasKeyPressed('Y')) menu.shortcutAction = EditorMenuAction::Redo;
        else if (input.WasKeyPressed('C')) menu.shortcutAction = EditorMenuAction::Copy;
        else if (input.WasKeyPressed('V')) menu.shortcutAction = shift ? EditorMenuAction::PasteWithBlanks : EditorMenuAction::Paste;
        else if (input.WasKeyPressed('F')) menu.shortcutAction = EditorMenuAction::FindReplace;
    }
    return menuBar_.Update(menu, state_.Document().Dirty());
}

bool EditorView::Update(const UpdateContext &context)
{
    bool leave = false;
    const auto &input = context.input;
    if (textRevision_ != texts_.Revision())
    {
        textRevision_ = texts_.Revision();
        state_.RequestRebuild();
    }
    try
    {
        if (alert_->IsOpen())
        {
            leave = UpdateAlert(input);
            if (state_.NeedsRebuild())
                Build();
            return leave;
        }
        if (auto rejected = fields_.Update(ActionContext()))
            state_.SetStatus(*rejected);
        const auto menu = UpdateMenu(input);
        if (menu.action)
            ExecuteMenuAction(*menu.action);
        // While a field has focus its keys type text; editor shortcuts wait.
        const bool typing = fields_.Editing();
        if (!menu.consumeKeyboard && !typing)
            leave = UpdateKeyboard(input);
        UpdateTimelineNavigation(input, !menu.consumeKeyboard && !typing, !menu.consumePointer);
        if (menu.consumePointer)
            sliderInput_.Reset(*canvas.Get());
        else
            UpdatePointer(context);
    }
    catch (const std::exception &e)
    {
        state_.SetStatus(e.what());
    }
    if (state_.NeedsRebuild())
        Build();
    return leave;
}

bool EditorView::UpdateKeyboard(const InputState &input)
{
    const bool controlDown = input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    const bool altDown = input.IsKeyDown(VK_LMENU) || input.IsKeyDown(VK_RMENU);
    bool leave = std::exchange(leaveRequested_, false);
    if (curves_)
    {
        // The Curves dialog is modal: Escape cancels it and nothing else reacts.
        if (input.WasKeyPressed(VK_ESCAPE))
            CloseCurves();
        return false;
    }
    if (findOpen_)
    {
        if (input.WasKeyPressed(VK_ESCAPE))
            CloseFind();
        return false;
    }
    if (input.WasKeyPressed(VK_ESCAPE))
    {
        // Escape clears the nearest state first: selection or placement, the panel, then the editor.
        const bool selectedNotes = !state_.SelectedNoteIds().empty() || state_.NoteSelectionRange().has_value();
        const bool interaction = state_.Mode().CancelInteraction();
        if (selectedNotes || interaction)
        {
            state_.SelectNotes({});
            state_.RequestRebuild();
        }
        else if (state_.Panel())
            state_.ClosePanel();
        else
            leave = true;
    }
    if (leave && state_.Document().Dirty())
    {
        ConfirmLeave();
        leave = false;
    }
    // A refused key shows why in the status line and ends this frame's keys without leaving.
    if (input.WasKeyPressed(VK_DELETE) && state_.ReportRefusal(state_.DeleteSelection()))
        return false;
    if (!controlDown && !altDown)
    {
        if (input.WasKeyPressed('Z') && state_.ReportRefusal(state_.SeekFirstNote()))
            return false;
        if (input.WasKeyPressed('X') && state_.ReportRefusal(state_.SeekLastNote()))
            return false;
    }
    if (!controlDown && !altDown)
        CurrentTab().UpdateKeys(input);
    if (input.WasKeyPressed(VK_LEFT) && state_.ReportRefusal(state_.Seek(state_.TimeMilliseconds() - 1)))
        return false;
    if (input.WasKeyPressed(VK_RIGHT) && state_.ReportRefusal(state_.Seek(state_.TimeMilliseconds() + 1)))
        return false;
    return leave;
}

void EditorView::UpdatePointer(const UpdateContext &context)
{
    const auto &input = context.input;
    toggleSelection_ = input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    rangeSelection_ = input.IsKeyDown(VK_LSHIFT) || input.IsKeyDown(VK_RSHIFT);
    shiftDown_ = rangeSelection_;
    UpdateSliders(context);
    const auto point = DesignPoint(input);
    if (!point)
        return;
    lastPointer_ = point;
    // The Find/Replace dialog is modal: its lanes take presses and drags, then its buttons.
    if (findOpen_)
    {
        if (UpdateFindPointer(input, *point) || !input.WasMouseButtonPressed(MouseButton::Left))
            return;
        const auto control = std::find_if(controls.rbegin(), controls.rend(),
                                          [point](const ::Control &c) { return c.rect.Contains(*point); });
        if (control != controls.rend())
        {
            auto action = control->click;
            action(ActionContext());
        }
        return;
    }
    // A failed build shows no tab body, so only the shell takes the pointer.
    if (!buildFailed_ && CurrentTab().UpdatePointer(input, *point))
        return;
    if (!input.WasMouseButtonPressed(MouseButton::Left))
        return;
    const bool doubleClick = IsDoubleClick(input, *point);
    if (std::ranges::none_of(fieldRects_, [&](const Rect &r) { return r.Contains(*point); }))
    {
        if (auto rejected = fields_.BlurAll(ActionContext()))
            state_.SetStatus(*rejected);
        keyboard_.Blur();
    }
    // A press that grabbed a slider belongs to that slider.
    const auto captured = sliderInput_.CapturedNode();
    if (captured == divisionSliderNode_->Id() || captured == timelineSliderNode_->Id())
        return;
    auto found = std::find_if(controls.rbegin(), controls.rend(),
                              [point](const ::Control &c) { return c.rect.Contains(*point); });
    if (found != controls.rend())
    {
        auto action = found->click;
        action(ActionContext());
        return;
    }
    if (!buildFailed_)
        CurrentTab().Press(input, *point, doubleClick);
}

bool EditorView::IsDoubleClick(const InputState &input, Point point)
{
    // Two left presses within the system double-click time and a few design pixels; a third starts over.
    const auto events = input.Events();
    const auto press = std::ranges::find_if(events, [](const InputEvent &event) {
        const auto *press = std::get_if<InputEvent::MouseButtonPress>(&event.kind);
        return press != nullptr && press->button == MouseButton::Left;
    });
    if (press == events.end())
        return false;
    const auto previous = std::exchange(lastPress_, PointerPress{press->performanceCounterTicks, point});
    const auto frequency = input.PerformanceCounterFrequency();
    if (!previous || frequency <= 0)
        return false;
    const double elapsedMs = static_cast<double>(press->performanceCounterTicks - previous->ticks) * 1000.0 /
                             static_cast<double>(frequency);
    const bool nearby = std::abs(point.x - previous->point.x) <= 4 && std::abs(point.y - previous->point.y) <= 4;
    const bool inTime = elapsedMs >= 0 && elapsedMs <= static_cast<double>(GetDoubleClickTime());
    if (!nearby || !inTime)
        return false;
    lastPress_.reset();
    return true;
}

void EditorView::UpdateTimelineNavigation(const InputState &input, bool keyboardAllowed, bool pointerAllowed)
{
    const bool control = input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    const bool modified = control || input.IsKeyDown(VK_LMENU) || input.IsKeyDown(VK_RMENU);
    if (keyboardAllowed && !modified && input.WasKeyPressed(VK_SPACE))
        state_.ReportRefusal(state_.TogglePlayback());
    if (!pointerAllowed || SceneWheelDelta(input) == 0)
        return;
    const int direction = SceneWheelDelta(input) > 0 ? -1 : 1;
    CurrentTab().Wheel(direction, DesignPoint(input), control);
    state_.RequestRebuild();
}

void EditorView::ExecuteMenuAction(EditorMenuAction action)
{
    // What each menu intent runs; the menu bar only names the intent (EditorMenuBar knows no view).
    struct MenuCommand
    {
        EditorMenuAction action;
        void (*run)(EditorView &);
    };
    static constexpr std::array commands{
        MenuCommand{EditorMenuAction::Save, [](EditorView &view) { view.SaveDocument(); }},
        MenuCommand{EditorMenuAction::Undo, [](EditorView &view) { view.state_.Undo(); }},
        MenuCommand{EditorMenuAction::Redo, [](EditorView &view) { view.state_.Redo(); }},
        MenuCommand{EditorMenuAction::Copy, [](EditorView &view) { view.state_.CopySelection(); }},
        MenuCommand{EditorMenuAction::Paste, [](EditorView &view) { view.Paste(false); }},
        MenuCommand{EditorMenuAction::PasteWithBlanks, [](EditorView &view) { view.Paste(true); }},
        MenuCommand{EditorMenuAction::FindReplace, [](EditorView &view) { view.OpenFind(); }},
        MenuCommand{EditorMenuAction::OpenYmmFolder,
                    [](EditorView &view) { view.OpenDocumentFolder(view.state_.MusicMetadataPath().value_or(std::filesystem::path{})); }},
        MenuCommand{EditorMenuAction::OpenYmpFolder,
                    [](EditorView &view) { view.OpenDocumentFolder(view.state_.Document().SourcePath()); }},
        MenuCommand{EditorMenuAction::OpenYmeFolder,
                    [](EditorView &view) { view.OpenDocumentFolder(view.state_.Document().Effects().sourcePath); }}};
    if (const auto command = std::ranges::find(commands, action, &MenuCommand::action); command != commands.end())
        command->run(*this);
}

void EditorView::OpenDocumentFolder(const std::filesystem::path &path)
{
    if (path.empty())
        throw std::runtime_error("The current document has no file location.");
    const auto directory = std::filesystem::absolute(path).parent_path();
    if (!std::filesystem::is_directory(directory))
        throw std::runtime_error("The current document folder does not exist.");
    const auto result = reinterpret_cast<INT_PTR>(
        ShellExecuteW(GetActiveWindow(), L"open", directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (result <= 32)
        throw std::runtime_error("Could not open the document folder (ShellExecute error " + std::to_string(result) + ").");
}

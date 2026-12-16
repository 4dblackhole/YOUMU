#include "EditorView.h"
#include "Presentation/SceneWheel.h"
#include "Presentation/UiKit.h"
#include <shellapi.h>
#include <algorithm>
#include <format>
#include <sstream>
#include <utility>
using namespace PhantomCore;

using namespace editor_ui;

PointerInput EditorView::PointerOf(const InputState &input, const float wheel) const
{
    PointerInput pointer{};
    const auto mapped =
        MapScreenPointer({static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
                         window_.Pixels(), *canvas.Get());
    pointer.available = input.IsMouseInsideWindow() && mapped.has_value();
    pointer.position = mapped.value_or(Point{});
    pointer.leftButtonDown = input.IsMouseButtonDown(MouseButton::Left);
    pointer.leftButtonPressed = input.WasMouseButtonPressed(MouseButton::Left);
    pointer.leftButtonReleased = input.WasMouseButtonReleased(MouseButton::Left);
    pointer.wheelDelta = wheel;
    return pointer;
}

void EditorView::ReleaseControls()
{
    if (alert_.has_value() && alert_->IsOpen())
        return;
    pointer_.Reset(*canvas.Get());
}

KeyboardResult EditorView::RouteInput(const InputState &input, const float wheel)
{
    pointer_.Process(*canvas.Get(), PointerOf(input, wheel));
    // A press on a field focuses it and places its caret; a press elsewhere blurs it. An open menu keeps the keys.
    const KeyboardCanvas keyboardCanvas{canvas.Get(), &pointer_, {}};
    return keyboard_.Process({&keyboardCanvas, 1}, {input.TextEvents(), textInput_.Get()});
}

void EditorView::ProcessActions()
{
    std::optional<EditorMenuAction> chosen;
    for (const auto &action : canvas.Get()->TakeActions())
    {
        if (auto rejected = fields_.ProcessAction(action, ActionContext()))
            state_->SetStatus(std::move(*rejected));
        auto answer = shell_.Handle(action, ActionContext());
        if (answer.refused)
            state_->SetStatus(std::move(*answer.refused));
        if (answer.menu)
            chosen = answer.menu;
        if (auto tab = CurrentTab().Handle(action, ActionContext()); tab.refused)
            state_->SetStatus(std::move(*tab.refused));
        if (action.source == divisionSliderNode_->Id())
            ChangeDivision(action);
    }
    // After the other actions: a menu's choice may save or open a dialog.
    if (chosen)
        ExecuteMenuAction(*chosen);
}

void EditorView::ChangeDivision(const Action &action)
{
    // A drag changes the division as it goes; a press that leaves the value (at the end, over a typed division
    // above 16) sets it when released.
    const bool moved = action.Type() == ActionType::ValueChanged || action.Type() == ActionType::ValueCommitted;
    if (!moved)
        return;
    const int division = static_cast<int>(std::lround(ui_kit::SliderOf(*divisionSliderNode_).Value()));
    if (state_->Score().division != division)
        state_->ReportRefusal(state_->SetDivision(division));
}

void EditorView::UpdateMenuKeys(const InputState &input, const bool typing)
{
    const bool alt = input.IsKeyDown(VK_LMENU) || input.IsKeyDown(VK_RMENU);
    // Under a dialog the menu bar is covered: its menus do not open.
    const bool dialog = DialogOpen();
    const bool fileKey = input.WasKeyPressed(VK_F10) || (alt && input.WasKeyPressed('F'));
    const bool editKey = alt && input.WasKeyPressed('E');
    const bool viewKey = alt && input.WasKeyPressed('V');
    if (!dialog && fileKey)
        shell_.Menus().Toggle(EditorMenu::File, true);
    else if (!dialog && editKey)
        shell_.Menus().Toggle(EditorMenu::Edit, true);
    else if (!dialog && viewKey)
        shell_.Menus().Toggle(EditorMenu::View, true);
    const auto shortcut = EditorShortcut(input, typing);
    if (!shortcut)
        return;
    // A shortcut closes every open menu (the menu bar's and a tab's) and runs its own action; Save first commits what
    // is being typed.
    ClosePopups();
    if (typing)
        EndEditing();
    ExecuteMenuAction(*shortcut);
}

void EditorView::EndEditing()
{
    // The router gives up the focus first, which commits a composition into the field's text.
    if (auto rejected = fields_.EndEditing(ActionContext(), keyboard_))
        state_->SetStatus(*rejected);
    UpdateForms();
}

void EditorView::UpdateForms()
{
    if (auto rejected = shell_.Update(ActionContext()))
        state_->SetStatus(*rejected);
    // Every tab: a field of a tab just hidden commits too.
    for (auto &tab : tabs_)
    {
        if (auto rejected = tab->UpdateFields(ActionContext()))
            state_->SetStatus(*rejected);
    }
}

bool EditorView::DialogOpen() const noexcept
{
    return curves_.has_value() || findOpen_;
}

bool EditorView::Typing() const
{
    const bool tabs = std::ranges::any_of(tabs_, [](const auto &tab) { return tab->Editing(); });
    return fields_.Editing() || shell_.Editing() || tabs;
}

bool EditorView::PopupOpen() const
{
    return canvas.Get()->Overlays().KeyboardHeldBy(OverlayTier::Popup);
}

void EditorView::ClosePopups()
{
    shell_.Menus().Close();
    canvas.Get()->Overlays().CloseTier(OverlayTier::Popup);
}

bool EditorView::PointerOnShell() const
{
    const auto hovered = pointer_.HoveredNode();
    const Visual2DNode *under = hovered.has_value() ? canvas.Get()->FindNode(*hovered) : nullptr;
    if (under == nullptr)
        return false;
    return shell_.Contains(*under) || CurrentTab().Contains(*under);
}

bool EditorView::Update(const UpdateContext &context)
{
    bool leave = false;
    const auto &input = context.input;
    if (textRevision_ != texts_->Revision())
    {
        textRevision_ = texts_->Revision();
        state_->RequestRebuild();
    }
    try
    {
        if (alert_->IsOpen())
        {
            leave = UpdateAlert(input);
            if (state_->NeedsRebuild())
                Build();
            return leave;
        }
        if (list_->IsOpen())
        {
            UpdateList(input);
            if (state_->NeedsRebuild())
                Build();
            shell_.Refresh(*state_);
            return false;
        }
        // What a menu (the menu bar's or a tab's) open at the start of this Update saw is its own: the editor below takes
        // no key or press.
        const bool menuWasOpen = PopupOpen();
        // A field typed in at the start of this Update keeps its keys (its Escape that ends the typing included).
        const bool typedIn = Typing();
        shiftDown_ = input.IsKeyDown(VK_LSHIFT) || input.IsKeyDown(VK_RSHIFT);
        // The editor reads the wheel itself (UpdateTimelineNavigation); its controls take none.
        static_cast<void>(RouteInput(input, 0.0F));
        ProcessActions();
        if (typedIn && !menuWasOpen)
            CurrentTab().UpdateTypingKeys(input);
        if (auto rejected = fields_.Update(ActionContext()))
            state_->SetStatus(*rejected);
        UpdateForms();
        // While a field has focus its keys type text; editor shortcuts wait (Save commits the field first).
        const bool typing = typedIn || Typing();
        UpdateMenuKeys(input, typing);
        const bool menuOpen = menuWasOpen || PopupOpen();
        if (!menuOpen && !typing)
            leave = UpdateKeyboard(input);
        UpdateTimelineNavigation(input, !menuOpen && !typing, !menuOpen);
        // A right press closes a menu too and erases nothing below it.
        if (menuOpen && input.WasMouseButtonPressed(MouseButton::Right))
            ClosePopups();
        if (!menuOpen)
            UpdatePointer(context);
        if (auto request = state_->TakeListRequest())
            OpenList(std::move(*request));
    }
    // Editor actions reach YOUMU.Chart, which reports a refused edit or a failed write by throwing.
    // style-allow(catch): an action's real error goes to the status line, not out of the editor.
    catch (const std::exception &e)
    {
        state_->SetStatus(EditorMessage::Literal(e.what()));
    }
    if (state_->NeedsRebuild())
        Build();
    shell_.Refresh(*state_);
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
    // A gesture of the tab's own (a row being moved) takes Escape first.
    if (input.WasKeyPressed(VK_ESCAPE) && !CurrentTab().CancelGesture())
    {
        // Escape clears the nearest state first: selection or placement, the panel, then the editor.
        const bool selectedNotes = !state_->SelectedNoteIds().empty() || state_->NoteSelectionRange().has_value();
        const bool interaction = state_->Mode().CancelInteraction();
        if (selectedNotes || interaction)
        {
            state_->SelectNotes({});
            state_->RequestRebuild();
        }
        else if (state_->Panel())
            state_->ClosePanel();
        else
            leave = true;
    }
    if (leave && state_->Document().Dirty())
    {
        ConfirmLeave();
        leave = false;
    }
    // A refused key shows why in the status line and ends this frame's keys without leaving.
    if (input.WasKeyPressed(VK_DELETE) && state_->ReportRefusal(state_->DeleteSelection()))
        return false;
    if (!controlDown && !altDown)
    {
        if (input.WasKeyPressed('Z') && state_->ReportRefusal(state_->SeekFirstNote()))
            return false;
        if (input.WasKeyPressed('X') && state_->ReportRefusal(state_->SeekLastNote()))
            return false;
    }
    if (!controlDown && !altDown)
        CurrentTab().UpdateKeys(input);
    if (altDown && !controlDown)
        CurrentTab().UpdateAltKeys(input);
    if (input.WasKeyPressed(VK_LEFT) && state_->ReportRefusal(state_->Seek(state_->TimeMilliseconds() - 1)))
        return false;
    if (input.WasKeyPressed(VK_RIGHT) && state_->ReportRefusal(state_->Seek(state_->TimeMilliseconds() + 1)))
        return false;
    return leave;
}

void EditorView::UpdatePointer(const UpdateContext &context)
{
    const auto &input = context.input;
    // A press the shell or a dialog takes below is no target's.
    pressedNow_ = false;
    toggleSelection_ = input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    rangeSelection_ = input.IsKeyDown(VK_LSHIFT) || input.IsKeyDown(VK_RSHIFT);
    const auto point = DesignPoint(input);
    if (!point)
        return;
    lastPointer_ = point;
    // A new press on a control of the shell (a footer button, the timeline, a tab) is that control's. A drag that began
    // below keeps going over the shell, so its release ends it.
    const bool pressed = input.WasMouseButtonPressed(MouseButton::Left) || input.WasMouseButtonPressed(MouseButton::Right);
    // A right press the tab takes over its own controls (an effect row's menu) reaches it.
    const bool tabRightPress = input.WasMouseButtonPressed(MouseButton::Right) && CurrentTab().TakesRightPress(*point);
    if (pressed && !tabRightPress && PointerOnShell())
        return;
    // The Find/Replace dialog is modal: its lanes take presses and drags, then its buttons.
    if (findOpen_)
    {
        if (UpdateFindPointer(input, *point) || !input.WasMouseButtonPressed(MouseButton::Left))
            return;
        if (const auto action = dialog_.ActionAt(*point))
            (*action)(ActionContext());
        return;
    }
    // Before the tab's gestures: the divider asks about a double press on itself.
    if (input.WasMouseButtonPressed(MouseButton::Left))
        RecordPress(input, *point);
    // A failed build shows no tab body, so only the shell takes the pointer.
    if (!buildFailed_ && CurrentTab().UpdatePointer(input, *point))
        return;
    if (!input.WasMouseButtonPressed(MouseButton::Left))
        return;
    if (std::ranges::none_of(fieldRects_, [&](const Rect &r) { return r.Contains(*point); }))
    {
        if (auto rejected = fields_.EndEditing(ActionContext(), keyboard_))
            state_->SetStatus(*rejected);
    }
    // A press that grabbed the division slider belongs to it.
    if (pointer_.CapturedNode() == divisionSliderNode_->Id())
        return;
    if (const auto action = ActionAt(*point))
    {
        (*action)(ActionContext());
        return;
    }
    if (!buildFailed_)
        CurrentTab().Press(input, *point, DoublePressOn(PressTarget::Chart));
}

std::optional<EditorAction> EditorView::ActionAt(const Point point) const
{
    // An open dialog covers everything under it; a tab's own surfaces stand over the view's.
    if (DialogOpen())
        return dialog_.ActionAt(point);
    auto action = buildFailed_ ? std::nullopt : CurrentTab().ActionAt(point);
    return action ? action : base_.ActionAt(point);
}

void EditorView::RecordPress(const InputState &input, const Point point)
{
    pairedTarget_.reset();
    const auto events = input.Events();
    const auto press = std::ranges::find_if(events, [](const InputEvent &event) {
        const auto *press = std::get_if<InputEvent::MouseButtonPress>(&event.kind);
        return press != nullptr && press->button == MouseButton::Left;
    });
    if (press == events.end())
        return;
    pressedNow_ = true;
    const auto previous = std::exchange(lastPress_, PointerPress{press->performanceCounterTicks, point, std::nullopt});
    const auto frequency = input.PerformanceCounterFrequency();
    if (!previous || frequency <= 0)
        return;
    const double elapsedMs = static_cast<double>(press->performanceCounterTicks - previous->ticks) * 1000.0 /
                             static_cast<double>(frequency);
    const bool nearby = std::abs(point.x - previous->point.x) <= 4 && std::abs(point.y - previous->point.y) <= 4;
    const bool inTime = elapsedMs >= 0 && elapsedMs <= static_cast<double>(GetDoubleClickTime());
    if (nearby && inTime)
        pairedTarget_ = previous->target;
}

bool EditorView::DoublePressOn(const PressTarget target) noexcept
{
    if (!pressedNow_ || !lastPress_.has_value())
        return false;
    lastPress_->target = target;
    if (pairedTarget_ != target)
        return false;
    // A third press starts over.
    lastPress_.reset();
    pairedTarget_.reset();
    return true;
}

void EditorView::UpdateTimelineNavigation(const InputState &input, bool keyboardAllowed, bool pointerAllowed)
{
    const bool control = input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    const bool modified = control || input.IsKeyDown(VK_LMENU) || input.IsKeyDown(VK_RMENU);
    if (keyboardAllowed && !modified && input.WasKeyPressed(VK_SPACE))
        state_->ReportRefusal(state_->TogglePlayback());
    if (!pointerAllowed || SceneWheelDelta(input) == 0)
        return;
    const int direction = SceneWheelDelta(input) > 0 ? -1 : 1;
    CurrentTab().Wheel(direction, DesignPoint(input), control);
    // What the wheel changed raised its own number (the time, a list, the zoom); the screen draws again.
    state_->RequestRedraw();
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
        MenuCommand{EditorMenuAction::Undo, [](EditorView &view) { view.state_->Undo(); }},
        MenuCommand{EditorMenuAction::Redo, [](EditorView &view) { view.state_->Redo(); }},
        MenuCommand{EditorMenuAction::Copy,
                    [](EditorView &view) { view.state_->ReportRefusal(view.state_->CopySelection()); }},
        MenuCommand{EditorMenuAction::Paste, [](EditorView &view) { view.Paste(false); }},
        MenuCommand{EditorMenuAction::PasteWithBlanks, [](EditorView &view) { view.Paste(true); }},
        MenuCommand{EditorMenuAction::FindReplace, [](EditorView &view) { view.OpenFind(); }},
        MenuCommand{EditorMenuAction::ResetLayout, [](EditorView &view) { view.ResetLayout(); }},
        MenuCommand{EditorMenuAction::OpenYmmFolder, [](EditorView &view)
                    { view.OpenDocumentFolder(view.state_->MusicMetadataPath().value_or(std::filesystem::path{})); }},
        MenuCommand{EditorMenuAction::OpenYmpFolder,
                    [](EditorView &view) { view.OpenDocumentFolder(view.state_->Document().SourcePath()); }},
        MenuCommand{EditorMenuAction::OpenYmeFolder,
                    [](EditorView &view) { view.OpenDocumentFolder(view.state_->Document().Effects().sourcePath); }}};
    if (const auto command = std::ranges::find(commands, action, &MenuCommand::action); command != commands.end())
        command->run(*this);
}

namespace
{
    // Opens the folder that holds the file in Explorer, or returns why it did not.
    std::optional<EditorMessage> ShowFolderOf(const std::filesystem::path &path)
    {
        if (path.empty())
            return EditorMessage::Keyed("Editor.errors.noFileLocation");
        std::error_code error;
        const auto directory = std::filesystem::absolute(path, error).parent_path();
        if (error || !std::filesystem::is_directory(directory, error))
            return EditorMessage::Keyed("Editor.errors.folderMissing");
        // ShellExecute returns a value above 32 when it succeeds.
        constexpr INT_PTR LastShellError = 32;
        const auto result = reinterpret_cast<INT_PTR>(
            ShellExecuteW(GetActiveWindow(), L"open", directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
        if (result <= LastShellError)
            return EditorMessage::Keyed("Editor.errors.folderOpenFailed",
                                        {EditorMessage::Literal(std::to_string(result))});
        return std::nullopt;
    }
} // namespace

void EditorView::OpenDocumentFolder(const std::filesystem::path &path)
{
    if (auto failed = ShowFolderOf(path))
        state_->SetStatus(std::move(*failed));
}

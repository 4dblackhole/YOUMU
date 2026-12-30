#include "App/AssetPaths.h"
#include "LogoStyle.h"
#include "LogoView.h"
#include "Presentation/UiModal.h"
#include "Presentation/SceneWheel.h"
using namespace PhantomCore;

using namespace logo_ui;

void LogoView::ProcessPointer(const InputState &input, const double deltaSeconds)
{
    canvasPointer_ = input.IsMouseInsideWindow()
                         ? MapScreenPointer(
                               {static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
                               window_.Pixels(), *nodes_->canvas)
                         : std::nullopt;

    PointerInput pointer{};
    pointer.available = canvasPointer_.has_value();
    pointer.position = canvasPointer_.value_or(Point{});
    pointer.leftButtonDown = input.IsMouseButtonDown(MouseButton::Left);
    pointer.leftButtonPressed = input.WasMouseButtonPressed(MouseButton::Left);
    pointer.leftButtonReleased = input.WasMouseButtonReleased(MouseButton::Left);
    pointer.timestampTicks = LatestPointerTimestamp(input);
    pointer.elapsedSeconds = deltaSeconds;
    // Only an open drop-down list takes the wheel through the router; the options drawer reads it itself.
    if (nodes_->canvas->Overlays().KeyboardHeldBy(OverlayTier::Popup))
        pointer.wheelDelta = SceneWheelDelta(input);
    inputRouter_.Process(*nodes_->canvas, pointer);
    if (const auto field = options_->TakeFocusRequest())
        ui_modal::FocusField(keyboard_, *nodes_->canvas, *field, textInput_.Get());
    const KeyboardCanvas keyboardCanvas{nodes_->canvas.Get(), &inputRouter_, {}};
    keys_ = keyboard_.Process({&keyboardCanvas, 1}, {input.TextEvents(), textInput_.Get()});
}

void LogoView::UpdateSelectionFromPointer(const InputState &input)
{
    // A stationary mouse must not steal focus back after keyboard navigation.
    // Selection follows the pointer only when a new mouse event occurred.
    if (!HasPointerActivity(input))
    {
        return;
    }

    if (const auto item = nodes_->MenuItemOf(inputRouter_.HoveredNode().value_or(NodeId{})))
        SetSelectedMenuItem(*item);
}

void LogoView::HandleKeyboard(const InputState &input)
{
    const bool previousPressed = input.WasKeyPressed(VK_UP) || input.WasKeyPressed(static_cast<std::uint16_t>('W'));
    const bool nextPressed = input.WasKeyPressed(VK_DOWN) || input.WasKeyPressed(static_cast<std::uint16_t>('S'));

    if (previousPressed)
    {
        SetSelectedMenuItem((selectedMenuIndex_ + MenuItems - 1) % MenuItems);
    }
    else if (nextPressed)
    {
        SetSelectedMenuItem((selectedMenuIndex_ + 1) % MenuItems);
    }

    if (input.WasKeyPressed(VK_RETURN))
    {
        ActivateMenuItem(selectedMenuIndex_);
    }
    HandlePlayerKeyboard(input);
}

void LogoView::HandlePlayerKeyboard(const InputState &input)
{
    // Space belongs to the player now; Enter alone runs the menu. Without a song the keys do nothing.
    if (!player_.HasSong())
        return;
    if (input.WasKeyPressed(VK_SPACE))
        command_.player = TitlePlayerCommand::TogglePlay{};
    else if (input.WasKeyPressed(VK_LEFT))
        command_.player = TitlePlayerCommand::Previous{};
    else if (input.WasKeyPressed(VK_RIGHT))
        command_.player = TitlePlayerCommand::Next{};
}

void LogoView::ShowMissingSongsFolders(const std::span<const std::filesystem::path> folders)
{
    if (options_)
        options_->ShowMissingSongsFolders(folders);
}

bool LogoView::ApplyOptionsAction(const Action &action)
{
    if (!options_->ProcessAction(action))
        return false;
    // A skin or language choice shows at once; the drawer's other options (a volume drag's every move among them)
    // change nothing the screen shows.
    RefreshSkinImages();
    if (textRevision_ != texts_->Revision())
        ApplyTexts();
    return true;
}

bool LogoView::ApplyMenuActions()
{
    // The first action answered ends the frame's action handling. The options drawer still hears every action of its
    // own: a slider's last move and its release can come in one Update, and only the release saves.
    bool handled = false;
    for (const Action &action : nodes_->canvas->TakeActions())
    {
        if (ApplyOptionsAction(action))
            handled = true;
        else if (!handled)
            handled = ApplyMenuAction(action);
    }
    return handled;
}

bool LogoView::ApplyMenuAction(const Action &action)
{
    const auto item = action.Type() == ActionType::Clicked ? nodes_->MenuItemOf(action.source) : std::nullopt;
    if (item == OptionIndex)
    {
        options_->Toggle();
        return true;
    }
    if (options_->IsOpen())
        return false;
    if (auto request = player_.ProcessAction(action))
    {
        command_.player = request;
        return true;
    }
    if (!item)
        return false;
    SetSelectedMenuItem(*item);
    ActivateMenuItem(*item);
    return true;
}

void LogoView::SetSelectedMenuItem(const std::size_t index)
{
    selectedMenuIndex_ = index;
    for (std::size_t buttonIndex = 0; buttonIndex < MenuItems; ++buttonIndex)
    {
        ApplyButtonSelectionStyle(nodes_->menuButtons[buttonIndex], *screenVisuals_, *skin_,
                                  buttonIndex == selectedMenuIndex_);
    }
    // The chosen item slides right, so the buttons move and hit-testing must follow.
    LayoutMenu();
    inputRouter_.InvalidateHitTest();
}

void LogoView::ActivateMenuItem(std::size_t index)
{
    // In the menu's order; Preferences opens its panel here and asks the Scene nothing.
    constexpr std::array<std::optional<LogoMenuCommand::Any>, MenuItems> commands{
        LogoMenuCommand::StartGame{}, LogoMenuCommand::OpenEditor{}, std::nullopt, LogoMenuCommand::Quit{}};
    static_assert(!commands[OptionIndex]);
    command_.menu = commands[index];
    if (!command_.menu)
        options_->Toggle();
}

bool LogoView::HasPointerActivity(const InputState &input) noexcept
{
    for (const InputEvent &event : input.Events())
    {
        if (event.Type() == InputEventType::MouseMoved ||
            event.Type() == InputEventType::MouseButtonPressed ||
            event.Type() == InputEventType::MouseButtonReleased)
        {
            return true;
        }
    }
    return false;
}

std::int64_t LogoView::LatestPointerTimestamp(const InputState &input) noexcept
{
    std::int64_t result{};
    for (const InputEvent &event : input.Events())
    {
        if (event.Type() == InputEventType::MouseMoved ||
            event.Type() == InputEventType::MouseButtonPressed ||
            event.Type() == InputEventType::MouseButtonReleased)
        {
            result = event.performanceCounterTicks;
        }
    }
    return result;
}

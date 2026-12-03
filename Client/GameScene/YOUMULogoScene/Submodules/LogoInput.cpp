#include "App/AssetPaths.h"
#include "LogoStyle.h"
#include "LogoView.h"
using namespace PhantomCore;

using namespace logo_ui;

void LogoView::ProcessPointer(const InputState &input)
{
    canvasPointer_ = input.IsMouseInsideWindow()
                         ? MapScreenPointer(
                               {static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
                               {static_cast<float>(width_), static_cast<float>(height_)}, *canvas_)
                         : std::nullopt;

    PointerInput pointer{};
    pointer.available = canvasPointer_.has_value();
    pointer.position = canvasPointer_.value_or(Point{});
    pointer.leftButtonDown = input.IsMouseButtonDown(MouseButton::Left);
    pointer.leftButtonPressed = input.WasMouseButtonPressed(MouseButton::Left);
    pointer.leftButtonReleased = input.WasMouseButtonReleased(MouseButton::Left);
    pointer.timestampTicks = LatestPointerTimestamp(input);
    inputRouter_.Process(*canvas_, pointer);
}

void LogoView::UpdateSelectionFromPointer(const InputState &input)
{
    // A stationary mouse must not steal focus back after keyboard navigation.
    // Selection follows the pointer only when a new mouse event occurred.
    if (!HasPointerActivity(input))
    {
        return;
    }

    const NodeId hovered = inputRouter_.HoveredNode().value_or(NodeId{});
    for (std::size_t index = 0; index < menuButtonIds_.size(); ++index)
    {
        if (hovered == menuButtonIds_[index])
        {
            SetSelectedMenuItem(index);
            return;
        }
    }
}

void LogoView::HandleKeyboard(const InputState &input)
{
    const bool previousPressed = input.WasKeyPressed(VK_UP) || input.WasKeyPressed(static_cast<std::uint16_t>('W'));
    const bool nextPressed = input.WasKeyPressed(VK_DOWN) || input.WasKeyPressed(static_cast<std::uint16_t>('S'));

    if (previousPressed)
    {
        SetSelectedMenuItem((selectedMenuIndex_ + menuButtons_.size() - 1) % menuButtons_.size());
    }
    else if (nextPressed)
    {
        SetSelectedMenuItem((selectedMenuIndex_ + 1) % menuButtons_.size());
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

bool LogoView::ApplyMenuActions()
{
    for (const Action &action : canvas_->TakeActions())
    {
        if (options_.ProcessAction(action))
        {
            RefreshSkinImages();
            ApplyTexts();
            return true;
        }
        if (action.Type() == ActionType::Clicked && action.source == menuButtonIds_[OptionIndex])
        {
            options_.Toggle();
            return true;
        }
        if (options_.IsVisible())
        {
            continue;
        }
        if (auto request = player_.ProcessAction(action))
        {
            command_.player = request;
            return true;
        }
        if (action.Type() != ActionType::Clicked)
        {
            continue;
        }

        for (std::size_t index = 0; index < menuButtonIds_.size(); ++index)
        {
            if (action.source == menuButtonIds_[index])
            {
                SetSelectedMenuItem(index);
                ActivateMenuItem(index);
                return true;
            }
        }
    }
    return false;
}

void LogoView::SetSelectedMenuItem(const std::size_t index)
{
    if (index >= menuButtons_.size() || selectionCursor_ == nullptr)
    {
        return;
    }

    selectedMenuIndex_ = index;
    for (std::size_t buttonIndex = 0; buttonIndex < menuButtons_.size(); ++buttonIndex)
    {
        ApplyButtonSelectionStyle(*menuButtons_[buttonIndex], screenVisuals_, skin_, buttonIndex == selectedMenuIndex_);
    }
    // The chosen item slides right, so the buttons move and hit-testing must follow.
    LayoutMenu();
    inputRouter_.InvalidateHitTest();
}

void LogoView::ActivateMenuItem(std::size_t index)
{
    // In the menu's order; Preferences opens its panel here and asks the Scene nothing.
    constexpr std::array<std::optional<LogoMenuCommand::Any>, std::tuple_size_v<decltype(menuButtons_)>> commands{
        LogoMenuCommand::StartGame{}, LogoMenuCommand::OpenEditor{}, std::nullopt, LogoMenuCommand::Quit{}};
    static_assert(!commands[OptionIndex]);
    command_.menu = commands[index];
    if (!command_.menu)
        options_.Toggle();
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

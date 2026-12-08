#include "GameplayPauseMenu.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiColors.h"
#include "Texts/GameScene/RhythmTestScene/PauseTexts.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

using namespace PhantomCore;

namespace
{

    // Only pointer movement retargets the focused row, so keyboard focus survives a still mouse.
    [[nodiscard]] bool PointerMoved(const Point current, const std::optional<Point> &previous) noexcept
    {
        if (!previous)
            return true;
        return current.x != previous->x || current.y != previous->y;
    }
} // namespace
void GameplayPauseMenu::Show(std::uint32_t width, std::uint32_t height, bool canResume, std::size_t measureCount)
{
    const bool changed = canResume_ != canResume;
    canResume_ = canResume;
    maxMeasures_ = std::max(std::size_t{4}, measureCount);
    if (visible_)
    {
        if (changed)
            RefreshRows();
        return;
    }
    width_ = width;
    height_ = height;
    // A choice saved on a longer chart opens at this chart's largest count.
    choice_.measures = std::min(choice_.measures, maxMeasures_);
    if (!handle_)
        handle_ = visuals_->CreateOwnedCanvas({{1280, 720}, CanvasScaleMode::FixedHeight, {}, 10});
    if (!handle_)
        throw std::runtime_error("Failed to create pause menu Canvas.");
    handle_.Get()->SetViewportSize({static_cast<float>(width), static_cast<float>(height)});
    visible_ = true;
    shownAt_ = std::chrono::steady_clock::now();
    focus_ = failed_ ? 2 : 0;
    lastPointer_.reset();
    Build();
    static_cast<void>(handle_.SetVisible(true));
}
void GameplayPauseMenu::SetChoice(const GameplayPauseChoice &choice) noexcept
{
    choice_.leadIn = choice.leadIn;
    choice_.measures = choice.measures;
}
void GameplayPauseMenu::SetPreparationFailed(const bool failed)
{
    if (failed_ == failed)
        return;
    failed_ = failed;
    if (failed)
        focus_ = 2;
    if (visible_)
        RefreshRows();
}
void GameplayPauseMenu::RefreshRows()
{
    if (!handle_)
        return;
    const auto &text = Pause(*texts_);
    const double seconds = static_cast<double>(choice_.leadIn.count()) / 1'000'000;
    // Only pending preparation says so; after a failure the values stay readable at 40%.
    const bool preparing = !canResume_ && !failed_;
    const std::array<std::wstring, 2> values{
        preparing ? std::wstring(text.preparing) : std::vformat(text.resumeValueFormat, std::make_wformat_args(seconds)),
        preparing ? std::wstring(text.preparing)
                  : std::vformat(text.rewindValueFormat, std::make_wformat_args(choice_.measures))};
    auto &canvas = *handle_.Get();
    if (auto *prep = canvas.FindNode(prepId_))
        prep->SetVisible(preparing);
    for (std::size_t i = 0; i < rows_.size(); ++i)
    {
        const bool available = i >= 2 || canResume_;
        auto *row = canvas.FindNode(rows_[i]);
        auto *frame = canvas.FindNode(frames_[i]);
        if (!row || !frame)
            continue;
        row->SetEnabled(available);
        // The selected row is cobalt with a gold left bar. A disabled row keeps its
        // surface and shows its caption and stepper at 40%.
        const bool selected = i == focus_ && available;
        frame->GetComponent<SpriteVisualComponent>()->SetImage(selected ? images_.rowSelected.Get()
                                                                        : images_.row.Get());
        if (auto *name = canvas.FindNode(names_[i]))
        {
            // A skin without its own selected name keeps its plain one on the selected row (SkinSetSelection::StateImage).
            const auto &selectedName = images_.selectedNames[i];
            auto &sprite = *name->GetComponent<SpriteVisualComponent>();
            sprite.SetImage(selected && selectedName ? selectedName.Get() : images_.names[i].Get());
            sprite.SetTint({1, 1, 1, available ? 1.0F : 0.4F});
        }
        if (i < values_.size())
        {
            if (auto *selector = canvas.FindNode(selectors_[i]))
            {
                auto &sprite = *selector->GetComponent<SpriteVisualComponent>();
                sprite.SetImage(selected ? images_.stepperSelected.Get() : images_.stepper.Get());
                sprite.SetTint({1, 1, 1, available ? 1.0F : 0.4F});
            }
            if (auto *value = canvas.FindNode(values_[i]))
            {
                auto &valueText = *value->GetComponent<TextVisualComponent>();
                if (valueText.Text() != values[i])
                {
                    valueText.SetText(values[i]);
                    valueText.SetFontSize(ValueTextSize());
                }
                valueText.SetTextColor({ui_colors::theme::Ink.red, ui_colors::theme::Ink.green, ui_colors::theme::Ink.blue,
                                        available ? 1.0F : 0.4F});
            }
            for (const auto id : {previous_[i], next_[i]})
                if (auto *arrow = canvas.FindNode(id))
                    arrow->SetEnabled(available);
        }
    }
}

void GameplayPauseMenu::AdjustValue(std::size_t index, int direction)
{
    const auto before = choice_;
    if (index == 0)
        choice_.leadIn = RhythmDuration{
            std::clamp(choice_.leadIn.count() + direction * 500'000, 0LL, 3'000'000LL)};
    if (index == 1)
    {
        if (direction < 0 && choice_.measures > 1)
            --choice_.measures;
        if (direction > 0 && choice_.measures < maxMeasures_)
            ++choice_.measures;
    }
    if (before.leadIn != choice_.leadIn || before.measures != choice_.measures)
        choiceChanged_ = true;
}
GameplayPauseCommand::Any GameplayPauseMenu::CommandOfRow(const std::size_t row) const
{
    const std::array<GameplayPauseCommand::Any, 4> commands{
        GameplayPauseCommand::Resume{choice_.leadIn}, GameplayPauseCommand::Rewind{choice_.measures},
        GameplayPauseCommand::Retry{}, GameplayPauseCommand::Retire{}};
    return commands[row];
}
void GameplayPauseMenu::ProcessActions(std::optional<GameplayPauseCommand::Any> &result)
{
    const auto actions = handle_.Get()->TakeActions();
    for (const auto &action : actions)
    {
        if (action.Type() != ActionType::Clicked)
            continue;
        for (std::size_t i = 0; i < rows_.size(); ++i)
        {
            if (action.source != rows_[i] || (i < 2 && !canResume_))
                continue;
            focus_ = i;
            result = CommandOfRow(i);
        }
        for (std::size_t i = 0; i < values_.size(); ++i)
        {
            const int direction = static_cast<int>(action.source == next_[i]) -
                                  static_cast<int>(action.source == previous_[i]);
            if (!direction || !canResume_)
                continue;
            focus_ = i;
            AdjustValue(i, direction);
            result.reset();
        }
    }
    if (!actions.empty())
        RefreshRows();
}
void GameplayPauseMenu::ProcessPointer(const InputState &input)
{
    auto &canvas = *handle_.Get();
    const auto p = input.IsMouseInsideWindow()
                       ? MapScreenPointer(
                             {static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
                             {static_cast<float>(width_), static_cast<float>(height_)}, canvas)
                       : std::nullopt;
    if (p && PointerMoved(*p, lastPointer_))
        for (std::size_t i = 0; i < rows_.size(); ++i)
        {
            const auto *row = canvas.FindNode(frames_[i]);
            if (!row)
                continue;
            const auto b = row->BoundsInCanvas();
            if (b.Contains(*p))
                focus_ = i;
        }
    lastPointer_ = p;
    PointerInput pointer;
    pointer.available = p.has_value();
    pointer.position = p.value_or(Point{});
    pointer.leftButtonDown = input.IsMouseButtonDown(MouseButton::Left);
    pointer.leftButtonPressed = input.WasMouseButtonPressed(MouseButton::Left);
    pointer.leftButtonReleased = input.WasMouseButtonReleased(MouseButton::Left);
    router_.Process(canvas, pointer);
}
std::optional<GameplayPauseCommand::Any> GameplayPauseMenu::HandleKey(std::uint16_t key)
{
    if (!visible_ || !handle_)
        return std::nullopt;
    const auto oldFocus = focus_;
    const auto before = choice_;
    if (key == VK_UP)
        focus_ = (focus_ + 3) % 4;
    if (key == VK_DOWN)
        focus_ = (focus_ + 1) % 4;
    const int direction = static_cast<int>(key == VK_RIGHT) - static_cast<int>(key == VK_LEFT);
    if (direction && canResume_)
        AdjustValue(focus_, direction);
    if (oldFocus != focus_ || before.leadIn != choice_.leadIn || before.measures != choice_.measures)
        RefreshRows();
    if (key == VK_RETURN && (focus_ >= 2 || canResume_))
        return CommandOfRow(focus_);
    return std::nullopt;
}
std::optional<GameplayPauseCommand::Any> GameplayPauseMenu::Update(const InputState &input)
{
    std::optional<GameplayPauseCommand::Any> result;
    if (!visible_ || !handle_)
        return result;
    if (textRevision_ != texts_->Revision())
        Build();
    AnimatePreparing();
    FitValues();
    const auto oldFocus = focus_;
    ProcessPointer(input);
    if (oldFocus != focus_)
        RefreshRows();
    for (const auto key : {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN})
        if (input.WasKeyPressed(static_cast<std::uint16_t>(key)))
            result = HandleKey(static_cast<std::uint16_t>(key));
    ProcessActions(result);
    return result;
}
void GameplayPauseMenu::AnimatePreparing()
{
    // The piece sweeps the band once every 1.6 seconds while preparation is pending.
    if (canResume_ || failed_ || !handle_)
        return;
    auto *piece = handle_.Get()->FindNode(prepPieceId_);
    auto *band = handle_.Get()->FindNode(prepId_);
    if (!piece || !band)
        return;
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - shownAt_).count();
    const auto phase = static_cast<float>(seconds / 1.6 - std::floor(seconds / 1.6));
    const float width = band->NodeSize().width * 0.25F;
    piece->SetBounds({(band->NodeSize().width - width) * phase, 0, width, band->NodeSize().height});
}
void GameplayPauseMenu::Hide() noexcept
{
    if (handle_)
        router_.Reset(*handle_.Get());
    static_cast<void>(handle_.SetVisible(false));
    visible_ = false;
    lastPointer_.reset();
}
void GameplayPauseMenu::OnResize(std::uint32_t width, std::uint32_t height)
{
    if (!width || !height)
        return;
    width_ = width;
    height_ = height;
    if (handle_)
    {
        handle_.Get()->SetViewportSize({static_cast<float>(width), static_cast<float>(height)});
        if (visible_)
            Build();
    }
}
void GameplayPauseMenu::Shutdown() noexcept
{
    Hide();
    handle_.Reset();
    images_ = {};
    rows_ = {};
    frames_ = {};
    selectors_ = {};
    prepId_ = prepPieceId_ = 0;
    names_ = {};
    values_ = {};
    previous_ = {};
    next_ = {};
    rootId_ = 0;
    failed_ = false;
}

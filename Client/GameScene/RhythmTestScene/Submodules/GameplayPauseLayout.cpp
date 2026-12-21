#include "GameplayPauseMenu.h"
#include "Presentation/Gameplay/GameplaySupport.h"
#include "App/AssetPaths.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiFonts.h"
#include "Texts/GameScene/RhythmTestScene/PauseTexts.h"
#include <algorithm>
#include <cmath>
#include <format>

using namespace PhantomCore;

namespace
{
    // Redesigned pause menu (UI-02), in logical units of the 1280x720 screen. The card is 293 wide: a slanted PAUSED
    // title, then Resume and Rewind with value steppers, a rule, and Retry and Retire. Each row's name is a skin image
    // with its icon. The slanted rows are 13 wider than the card and jut 6.5 to the left.
    constexpr float MenuWidth = 293, MenuHeight = 307, TitleHeight = 30;
    constexpr float RowWidth = MenuWidth + 13, RowHeight = 52, RowLeft = -6.5F;
    constexpr std::array<float, 4> RowTops{46, 108, 193, 255};
    constexpr float RuleTop = 176, RuleInset = 12;
    constexpr float NameLeft = 22, StepperWidth = 136, StepperHeight = 36, StepperRight = 14.5F;
    // The value between the stepper's chevrons: 64 wide, its text 13 high, down to 9 when it would not fit.
    constexpr float ValueInset = 36, ValueWidth = StepperWidth - ValueInset * 2, ValueFontSize = 13, MinimumValueFontSize = 9;
    constexpr float StepperLeft = RowWidth - StepperRight - StepperWidth;
    constexpr float PrepTop = 35, PrepHeight = 6, PrepWidth = MenuWidth - 23;
    constexpr Color White{1, 1, 1, 1}, Clear{0, 0, 0, 0};
    // The rows' name images in row order; the skin's Name.Selected is the name on the selected row.
    constexpr std::array<const char *, 4> NameKeys{"Pause.Resume", "Pause.Rewind", "Pause.Retry", "Pause.Retire"};

    VisualStyle Transparent()
    {
        VisualStyle style;
        style.normal = style.hovered = style.pressed = style.disabled = Clear;
        return style;
    }
} // namespace

void GameplayPauseMenu::Build()
{
    auto &canvas = *handle_.Get();
    router_.Reset(canvas);
    if (rootId_)
        static_cast<void>(canvas.RemoveNode(rootId_));
    const auto size = canvas.LogicalSize();
    auto &root = canvas.CreateNode(Anchor::Center, "Pause.Root");
    rootId_ = root.Id();
    const auto image = [this](const wchar_t *key) { return LeaseSkinImage(*visuals_, *skin_, InGame(*skin_, key)); };
    images_ = {image(L"PauseBackdrop"), image(L"Pause.PrepTrack"), image(L"Pause.PrepFill"), image(L"Pause.Row"),
               image(L"Pause.Row.Selected"), image(L"Pause.Stepper"), image(L"Pause.Stepper.Selected")};
    for (std::size_t i = 0; i < NameKeys.size(); ++i)
    {
        images_.names[i] = LeaseSkinImage(*visuals_, *skin_, InGame(*skin_, NameKeys[i]));
        images_.selectedNames[i] =
            LeaseSkinImage(*visuals_, *skin_, skin_->StateImage("InGame", NameKeys[i], "Selected"));
    }
    // A hatched navy veil instead of blurred glass; an image sprite so it blends over the play screen.
    static_cast<void>(CreateSprite(root, {-size.width / 2, -size.height / 2, size.width, size.height},
        images_.backdrop.Get(), "Pause.Dim"));
    auto &menu = root.CreateChild("Pause.Panel");
    menu.SetSize({MenuWidth, MenuHeight});
    menu.SetPivot({.5F, .5F});
    const float scale = std::min(1.0F, std::max(size.width - 32, 1.0F) / (RowWidth + 13));
    menu.Transform().SetScale(scale, scale, 1);

    auto &title = CreateLabel(menu, {0, MenuHeight - TitleHeight, MenuWidth, TitleHeight},
                              std::wstring(Pause(*texts_).title), "Pause.Title");
    auto &titleText = *title.GetComponent<TextVisualComponent>();
    auto face = fonts_->Number(800);
    titleText.SetFont(std::move(face.font));
    titleText.SetFontWeight(face.weight);
    titleText.SetFontSize(30);
    titleText.SetTextColor(White);

    // Thin progress band under the title while Resume/Rewind are still preparing.
    auto &prep = CreateSprite(menu, {0, MenuHeight - PrepTop - PrepHeight, PrepWidth, PrepHeight},
                              images_.prepTrack.Get(), "Pause.Preparing");
    prepId_ = prep.Id();
    auto &piece = CreateSprite(prep, {0, 0, PrepWidth * 0.25F, PrepHeight},
                               images_.prepFill.Get(), "Pause.PreparingPiece");
    piece.GetComponent<SpriteVisualComponent>()->SetUvTransform({0.25F, 1.0F}, {});
    prepPieceId_ = piece.Id();

    auto &rule = CreatePanel(menu, {RuleInset, MenuHeight - RuleTop - 1, MenuWidth - RuleInset * 2, 1}, "Pause.Rule");
    auto &ruleSprite = *rule.GetComponent<SpriteVisualComponent>();
    ruleSprite.SetTint({1, 1, 1, .5F});
    ruleSprite.SetCornerRadius(0);

    for (std::size_t i = 0; i < rows_.size(); ++i)
        BuildRow(menu, i);
    textRevision_ = texts_->Revision();
    RefreshRows();
    router_.InvalidateHitTest();
}

void GameplayPauseMenu::BuildRow(Visual2DNode &parent, std::size_t index)
{
    auto &frame = CreateSprite(parent, {RowLeft, MenuHeight - RowTops[index] - RowHeight, RowWidth, RowHeight},
                               images_.row.Get(), "Pause.Row." + std::to_string(index));
    frames_[index] = frame.Id();
    // The action covers the row up to the stepper; a stepper click only changes its value.
    auto &action = CreateButton(frame, {0, 0, index < 2 ? StepperLeft - 8 : RowWidth, RowHeight}, L"",
                                   std::format("Pause.{}", index));
    action.GetComponent<SpriteVisualComponent>()->SetStyle(Transparent());
    rows_[index] = action.Id();
    // The name with its icon at its 1080p size, centred on the row's height. Retire's is set apart by the rule and
    // its danger colour, which the image carries.
    const auto name = images_.names[index].Get();
    // A name the skin cannot draw takes no room (the row still works).
    const auto size = TryScaledImageSize(*visuals_, name).value_or(Size{});
    names_[index] =
        CreateSprite(action, {NameLeft, (RowHeight - size.height) * 0.5F, size.width, size.height}, name, "Pause.Name")
            .Id();
    if (index < 2)
        BuildSelector(frame, index);
}

void GameplayPauseMenu::BuildSelector(Visual2DNode &parent, std::size_t index)
{
    // The stepper art already contains both chevrons; the buttons are their hit areas.
    auto &selector = CreateSprite(parent, {StepperLeft, (RowHeight - StepperHeight) * 0.5F, StepperWidth,
                                           StepperHeight},
                                  images_.stepper.Get(), "Pause.Selector");
    selectors_[index] = selector.Id();
    for (const int direction : {-1, 1})
    {
        auto &button = CreateButton(selector, {direction < 0 ? 2.0F : StepperWidth - 34, 2, 32, 32}, L"",
                                       std::format("Pause.{}.{}", index, direction < 0 ? "Previous" : "Next"));
        button.GetComponent<SpriteVisualComponent>()->SetStyle(Transparent());
        (direction < 0 ? previous_ : next_)[index] = button.Id();
    }
    auto &value = CreateLabel(selector, {ValueInset, 0, ValueWidth, StepperHeight}, L"", "Pause.Value");
    auto &valueText = *value.GetComponent<TextVisualComponent>();
    auto face = fonts_->Number(700, false);
    valueText.SetFont(std::move(face.font));
    valueText.SetFontWeight(face.weight);
    valueText.SetFontSize(ValueFontSize);
    valueText.SetTextColor(ui_colors::theme::Ink);
    valueText.SetHorizontalAlignment(TextAlignment::Center);
    values_[index] = value.Id();
}

void GameplayPauseMenu::FitValues()
{
    if (!handle_)
        return;
    for (const auto id : values_)
    {
        auto *value = handle_.Get()->FindNode(id);
        auto *text = value ? value->GetComponent<TextVisualComponent>() : nullptr;
        if (text == nullptr)
            continue;
        // The renderer measures each new text or size once it drew it; until then there is nothing to fit.
        const auto measured = text->MeasuredSize();
        if (!measured || measured->width <= ValueWidth)
            continue;
        const float fitted = text->FontSize() * ValueWidth / measured->width;
        text->SetFontSize(std::max(MinimumValueFontSize, std::floor(fitted * 2) / 2));
    }
}

float GameplayPauseMenu::ValueTextSize() noexcept
{
    return ValueFontSize;
}

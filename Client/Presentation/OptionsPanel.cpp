#include "OptionsPanel.h"
#include "OptionsPanel/Submodules/OptionsAudio.h"
#include "OptionsPanel/Submodules/OptionsDifficulty.h"
#include "OptionsPanel/Submodules/OptionsDisplay.h"
#include "OptionsPanel/Submodules/OptionsGeneral.h"
#include "OptionsPanel/Submodules/OptionsInput.h"
#include "OptionsPanel/Submodules/OptionsModes.h"
#include "OptionsPanel/Submodules/OptionsPanelStyle.h"
#include "OptionsPanel/Submodules/OptionsSkin.h"
#include "App/FolderDialog.h"
#include "Presentation/SceneWheel.h"
#include "Presentation/UiKit.h"
#include "Presentation/SkinVisualComponent.h"

#include "Texts/Options/OptionTexts.h"
#include "Contract/ContractFailure.h"
#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    constexpr Color Transparent{1, 1, 1, 0};
    constexpr float StatusTextWidth = 282, StatusLineHeight = 18;

    template <class... Groups>
    [[nodiscard]] OptionsCategory MakeCategory(OptionsContext &context, OptionsCategoryTitle title)
    {
        OptionsCategory category{std::move(title), {}};
        (category.groups.push_back(std::make_unique<Groups>(context)), ...);
        return category;
    }

    // The categories in rail order.
    [[nodiscard]] std::vector<OptionsCategory> CreateCategories(OptionsContext &context)
    {
        std::vector<OptionsCategory> categories;
        categories.push_back(
            MakeCategory<OptionsGeneral>(context, {"General", "Icons.settings", "Options.sections.General"}));
        categories.push_back(
            MakeCategory<OptionsDisplay>(context, {"Display", "Icons.display", "Options.sections.Display"}));
        auto &visual = categories.emplace_back(MakeCategory<OptionsSkin, OptionsDifficulty>(
            context, {"Visual", "Icons.brush", "Options.sections.Visual"}));
        std::ranges::move(CreateModeDifficultyOptions(context), std::back_inserter(visual.groups));
        categories.push_back(MakeCategory<OptionsAudio>(context, {"Audio", "Icons.volume", "Options.sections.Audio"}));
        categories.push_back(MakeCategory<OptionsInput>(context, {"Input", "Icons.keyboard", "Options.sections.Input"}));
        return categories;
    }

    // Takes every press over its node and lets the wheel through to what lies below.
    class ScreenCoverComponent final : public Visual2DComponent
    {
      public:
        [[nodiscard]] bool HitTest(const Point localPosition) const override
        {
            const Size size = Owner().NodeSize();
            return Rect{0, 0, size.width, size.height}.Contains(localPosition);
        }
        [[nodiscard]] bool PassesWheel() const noexcept override { return true; }
    };
} // namespace

OptionsPanel::OptionsPanel(Visual2DCanvas &canvas, AudioSystem &audio, TextCatalog &texts, OptionSettings &options,
                           SkinSetSelection &skin, const UiTheme &theme, IWindowControl *window,
                           ScreenVisual2DManager *visuals)
    : tooltip_(canvas, theme.Tooltip()), texts_(texts), options_(options), skin_(skin), theme_(theme), visuals_(visuals),
      audio_(audio), window_(window), canvas_(canvas)
{
    // The groups see the panel only as OptionsContext, a private base converted here inside the class.
    for (auto &category : CreateCategories(static_cast<OptionsContext &>(*this)))
    {
        sections_.push_back({.title = std::move(category.title),
                             .firstGroup = groups_.size(),
                             .groupCount = category.groups.size()});
        std::ranges::move(category.groups, std::back_inserter(groups_));
    }
    for (const auto &group : groups_)
        group->Load();
    CreateFrame();
    CreateRail();
    CreateSections();
    RefreshTexts();
    panel_->SetVisible(false);
}

OptionsPanel::~OptionsPanel()
{
    // The Canvas goes after this panel; the groups and the rail drop what its nodes would call back.
    for (const auto &group : groups_)
        group->Shutdown();
    ui_node::Require<PointerReceiverComponent>(*rail_).SetHandler({});
}

void OptionsPanel::CreateFrame()
{
    auto &leftAnchor = canvas_->AnchorNode(Anchor::MiddleLeft);
    leftAnchor.SetZIndex(100);
    dim_ = CreatePanel(leftAnchor, {}, "Options.ScreenDim");
    dim_->SetZIndex(99);
    ui_node::Require<SpriteVisualComponent>(*dim_).SetCornerRadius(0.0F);
    dim_->AddComponent<ScreenCoverComponent>();
    dim_->SetVisible(false);
    panel_ = CreatePanel(leftAnchor, {-PanelWidth, -PanelHeight * 0.5F, PanelWidth, PanelHeight}, "Options.Panel");
    panel_->SetZIndex(100);
    SetPanelColor(*panel_, DrawerColor);
    BindPart(*panel_, "Drawer");
    panel_->AddComponent<RectangleCollider2DComponent>();
    panel_->AddComponent<PointerReceiverComponent>();
    panelId_ = panel_->Id();

    // Header: title and close button above the scrolling body.
    title_ = CreateCaption(theme_->Fonts(), *panel_, {BodyLeft + 24, 21, 240, 30}, 26, 900, HeadingColor,
                           "Options.Title");
    close_ = ui_kit::Button(theme_->GhostButton(), *panel_, TopLeft({PanelWidth - 46, 18, 32, 32}, PanelHeight), L"",
                             "Options.Close");
    CreateIcon(*close_, {6, 6, 20, 20}, "Icons.x", ui_colors::theme::BrandText, "Icon");
    headerRule_ = CreateSprite(*panel_, TopLeft({BodyLeft, HeaderHeight - 1, BodyWidth, 1}, PanelHeight), {},
                                "Options.HeaderRule");
    SetPanelColor(*headerRule_, ui_colors::theme::Rule);

    viewport_ = ui_kit::ScrollView(*panel_, {}, ScrollAxis::Vertical, BodyWheelStep, "Options.Viewport");
    // A left drag on the body's blank area scrolls it (the engine view); the panel's own blank area does it below.
    View().SetDragScrolls(true);
    content_ = View().Content().CreateChild("Options.Content");
    scrollbar_ = ui_kit::Scrollbar(*theme_, *viewport_, {}, "Options.Scrollbar");

    // Footer: recovery and error notices stay outside the scrolling body.
    footer_ = panel_->CreateChild("Options.Footer");
    footerRule_ = CreateSprite(*footer_, {}, {}, "Rule");
    SetPanelColor(*footerRule_, ui_colors::theme::Rule);
    statusBar_ = CreateSprite(*footer_, {}, {}, "Bar");
    statusIcon_ = CreateSprite(*footer_, {}, {}, "Icon");
    ApplyIcon(icons_.emplace_back(Icon{*statusIcon_, "Icons.alert", {}}));
    statusLabel_ = CreateLabel(*footer_, {}, L"", "Options.Status");
    StyleText(theme_->Fonts(), ui_node::Require<TextVisualComponent>(*statusLabel_), 13, 400,
                 ui_colors::theme::Danger);
    footer_->SetVisible(false);
}

void OptionsPanel::BindPart(Visual2DNode &node, std::string key)
{
    if (visuals_.Get())
        BindSkinPart(node, *visuals_, *skin_, "Options", std::move(key));
}

Visual2DNode &OptionsPanel::CreateIcon(Visual2DNode &parent, const Rect bounds, std::string key, const Color tint,
                                       std::string name)
{
    auto &icon = CreateSprite(parent, TopLeft(bounds, parent.NodeSize().height), {}, std::move(name));
    SetPanelColor(icon, tint);
    ApplyIcon(icons_.emplace_back(Icon{icon, std::move(key), {}}));
    return icon;
}

void OptionsPanel::SetIconKey(Visual2DNode &icon, std::string key)
{
    const auto entry = std::ranges::find_if(icons_, [&icon](const Icon &held) { return &held.node.get() == &icon; });
    if (entry == icons_.end())
        FailContract("An options icon must be created before its key changes.");
    if (entry->key == key)
        return;
    entry->key = std::move(key);
    ApplyIcon(*entry);
}

void OptionsPanel::ApplyIcon(Icon &icon)
{
    auto image = visuals_ ? LeaseSkinImage(*visuals_, *skin_, skin_->Image("Common", icon.key)) : ImageLease{};
    auto &sprite = ui_node::Require<SpriteVisualComponent>(icon.node.get());
    // Without an icon image the node would draw a solid tinted square, so it stays transparent.
    auto style = sprite.Style();
    const float alpha = image ? 1.0F : 0.0F;
    style.normal.alpha = style.hovered.alpha = style.pressed.alpha = style.disabled.alpha = alpha;
    sprite.SetStyle(style);
    if (!image)
        return;
    sprite.SetImage(image.Get());
    icon.image = std::move(image);
}

void OptionsPanel::RefreshIcons()
{
    for (auto &icon : icons_)
        ApplyIcon(icon);
}

void OptionsPanel::SkinChanged()
{
    RefreshIcons();
    for (const auto &group : groups_)
        group->OnSkinChanged();
}

void OptionsPanel::Toggle()
{
    targetOpen_ = !targetOpen_;
    tooltip_.Hide();
    // Every drag stops and the key modal closes, whichever way the panel goes. The engine ends the drags of the
    // drawer's controls (sliders, the offset field) and puts their values back.
    panel_->EndPresses();
    for (const auto &group : groups_)
        group->OnToggle();
    CancelKeyboardEdit();
    CollapseCombos();
    railPointerInside_ = false;
    // EndPresses above also ended the stay the router knows, so a new one is told.
    railStayed_ = false;
    outsidePress_.reset();
    if (railExpanded_)
    {
        railExpanded_ = false;
        ApplyRailWidth();
    }
    if (targetOpen_)
    {
        for (const auto &group : groups_)
            group->OnOpened();
        RefreshIcons();
    }
    panel_->SetVisible(true);
    ApplyAnimationPosition();
    dragging_ = false;
    previousDragPoint_.reset();
    hitTestDirty_ = true;
}

void OptionsPanel::Update(const double deltaSeconds)
{
    // A new saved value or a new theme (the skin chosen here gives its controls new parts) refreshes the drawer; new
    // volumes alone (Alt+wheel, a volume slider) refresh only the volume rows.
    if (optionRevision_ != options_->Revision() || themeRevision_ != theme_->Revision())
        RefreshTexts();
    else if (volumeRevision_ != options_->VolumeRevision())
    {
        for (const auto &group : groups_)
            group->OnVolumesChanged();
        volumeRevision_ = options_->VolumeRevision();
    }
    if (IsVisible())
    {
        for (const auto &group : groups_)
            group->Update(deltaSeconds);
    }
    const float direction = targetOpen_ ? 1.0F : -1.0F;
    animationProgress_ = std::clamp(
        animationProgress_ + direction * static_cast<float>(deltaSeconds / AnimationSeconds), 0.0F, 1.0F);
    ApplyAnimationPosition();
    UpdateRailExpansion();
    RefreshRail();
    if (!IsVisible())
        panel_->SetVisible(false);
}

void OptionsPanel::Close(Visual2DInputRouter *inputRouter)
{
    // The drags of the drawer's controls end and put their values back (a screen position drag is the Display
    // group's own and still moves the window on its release).
    panel_->EndPresses();
    CancelKeyboardEdit();
    tooltip_.Hide();
    // Closing is idempotent: another ESC during the slide must not reopen it.
    targetOpen_ = false;
    dragging_ = false;
    previousDragPoint_.reset();
    outsidePress_.reset();
    // The screen behind takes input again at once, while the drawer still slides out.
    ApplyAnimationPosition();
    for (const auto &group : groups_)
        group->OnClosed();
    railPointerInside_ = false;
    CollapseCombos();
    if (inputRouter)
        inputRouter->Reset(*canvas_);
    else
        hitTestDirty_ = true;
}

bool OptionsPanel::OwnsKeyboard() const noexcept
{
    return std::ranges::any_of(groups_, [](const auto &group) { return group->OwnsKeyboard(); });
}

void OptionsPanel::CancelKeyboardEdit()
{
    for (const auto &group : groups_)
        group->CancelKeyboardEdit();
}

void OptionsPanel::CancelOtherKeyboardEdits(const OptionsGroup &keeper)
{
    for (const auto &group : groups_)
        if (group.get() != &keeper)
            group->CancelKeyboardEdit();
}

OptionsGroup *OptionsPanel::ModalGroup() const noexcept
{
    const auto shown = std::ranges::find_if(groups_, [](const auto &group) {
        return group->VisibleModal() != nullptr;
    });
    return shown == groups_.end() ? nullptr : shown->get();
}

bool OptionsPanel::HandleKey(std::uint16_t virtualKey, Visual2DInputRouter &inputRouter)
{
    if (!targetOpen_)
        return false;
    if (virtualKey != VK_ESCAPE)
    {
        // One keyboard edit at a time: the group that holds it takes the key.
        const auto editing = std::ranges::find_if(groups_, [](const auto &group) {
            return group->OwnsKeyboard();
        });
        if (editing == groups_.end())
            return false;
        (*editing)->HandleKey(virtualKey);
        return true;
    }
    if (auto *modal = ModalGroup())
    {
        modal->EscapeModal();
        inputRouter.Reset(*canvas_);
        return true;
    }
    Close(&inputRouter);
    return true;
}

bool OptionsPanel::ProcessInput(const InputState &input, const std::optional<Point> canvasPointer,
                                const NodeId hoveredNode, Visual2DInputRouter &inputRouter,
                                const KeyboardResult &keys)
{
    if (hitTestDirty_)
    {
        inputRouter.InvalidateHitTest();
        hitTestDirty_ = false;
    }
    // Rail names matter while the rail is folded; the key modal has no hints.
    auto *modal = ModalGroup();
    const bool hints = targetOpen_ && modal == nullptr;
    tooltip_.Update(input, inputRouter, hints && !railExpanded_);
    if (modal != nullptr && modal->ProcessModalInput(input, keys))
    {
        // Closed by its own key, it gives the drawer back in the next Update.
        const auto *shown = modal->VisibleModal();
        if (shown == nullptr)
            inputRouter.Reset(*canvas_);
        return shown == nullptr || !canvasPointer || !shown->BoundsInCanvas().Contains(*canvasPointer);
    }
    if (input.WasKeyPressed(VK_ESCAPE) && HandleKey(VK_ESCAPE, inputRouter))
        return true;
    if (OwnsKeyboard())
    {
        bool consumed = false;
        for (const auto &event : input.Events())
            if (const auto *press = std::get_if<InputEvent::KeyPress>(&event.kind))
                consumed |= HandleKey(press->virtualKey, inputRouter);
        if (consumed)
            return true;
    }
    modal = ModalGroup();
    if (modal != nullptr)
    {
        modal->UpdateModal(hoveredNode);
        return !canvasPointer || !modal->VisibleModal()->BoundsInCanvas().Contains(*canvasPointer);
    }
    if (!IsVisible())
        return false;
    railPointerInside_ = canvasPointer.has_value() && rail_->BoundsInCanvas().Contains(*canvasPointer);
    if (ProcessPointer(input, canvasPointer, hoveredNode, inputRouter))
        return true;
    CloseOnOutsideClick(input, hoveredNode, inputRouter);
    return false;
}

void OptionsPanel::CloseOnOutsideClick(const InputState &input, const NodeId hoveredNode, Visual2DInputRouter &inputRouter)
{
    const bool outside = hoveredNode == dim_->Id();
    for (const MouseButton button : {MouseButton::Left, MouseButton::Right, MouseButton::Middle})
    {
        if (outside && input.WasMouseButtonPressed(button))
            outsidePress_ = button;
        if (outsidePress_ != button || input.IsMouseButtonDown(button))
            continue;
        // Up again: over the drawer, or because another window came to the front, it closes nothing.
        outsidePress_.reset();
        if (outside && input.WasMouseButtonReleased(button))
            Close(&inputRouter);
    }
}

bool OptionsPanel::TakesWheelAt(const std::optional<Point> pointer) const noexcept
{
    // A window over the drawer has lists of its own, which take the wheel from the router.
    const bool takes = targetOpen_ && ModalGroup() == nullptr;
    return takes && pointer.has_value() && panel_->BoundsInCanvas().Contains(*pointer);
}

bool OptionsPanel::ProcessPointer(const InputState &input, const std::optional<Point> canvasPointer,
                                  const NodeId hoveredNode, Visual2DInputRouter &inputRouter)
{
    // A slider drag holds the frame; a finished offset or position drag also drops the release's click.
    for (const auto &group : groups_)
    {
        const auto pointer = group->ProcessPointer(input, canvasPointer, hoveredNode);
        if (pointer == OptionsPointer::Sliding)
            return false;
        if (pointer == OptionsPointer::Consumed)
            return true;
    }
    // Sliding out, the drawer no longer scrolls.
    if (!targetOpen_)
        return false;
    // The bar drags the view itself, also outside the panel.
    FollowScroll(inputRouter);
    const bool insidePanel = canvasPointer.has_value() && panel_->BoundsInCanvas().Contains(*canvasPointer);
    if (!insidePanel && !BarDragging())
    {
        dragging_ = false;
        previousDragPoint_.reset();
        return false;
    }
    if (!insidePanel)
        return false;

    // The wheel anywhere in the drawer scrolls the body, or the list under it; the Scene gives the router no wheel there (TakesWheelAt).
    const float wheel = AnyComboExpanded() ? 0.0F : SceneWheelDelta(input);
    const auto scrolls = [&](const auto &group) { return group->ScrollAt(*canvasPointer, wheel); };
    if (wheel != 0.0F && std::ranges::any_of(groups_, scrolls))
        inputRouter.InvalidateHitTest();
    else if (wheel != 0.0F)
        ScrollBodyBy(-wheel * View().WheelStep(), inputRouter);

    const bool middlePressed = input.WasMouseButtonPressed(MouseButton::Middle);
    const bool blankLeftPressed = hoveredNode == panelId_ && input.WasMouseButtonPressed(MouseButton::Left);
    if (middlePressed || blankLeftPressed)
    {
        dragging_ = true;
        previousDragPoint_ = canvasPointer;
    }
    if (dragging_ && previousDragPoint_.has_value())
    {
        const float delta = canvasPointer->y - previousDragPoint_->y;
        previousDragPoint_ = canvasPointer;
        ScrollBodyBy(delta, inputRouter);
    }
    if (input.WasMouseButtonReleased(MouseButton::Middle) || input.WasMouseButtonReleased(MouseButton::Left))
    {
        dragging_ = false;
        previousDragPoint_.reset();
    }
    return false;
}

bool OptionsPanel::ProcessAction(const Action &action)
{
    if (action.Type() == ActionType::Dismissed)
    {
        const bool dismissed =
            std::ranges::any_of(groups_,
                                [&action](const auto &group) { return group->ProcessDismissed(action); });
        if (dismissed)
            return true;
    }
    if (!targetOpen_)
        return false;
    if (!CanProcessAction(action.source))
        return false;
    if (action.Type() == ActionType::Clicked)
    {
        if (action.source == close_->Id())
        {
            Close(nullptr);
            return true;
        }
        for (std::size_t i = 0; i < sections_.size(); ++i)
            if (action.source == sections_[i].railButton->Id())
            {
                ScrollToSection(i);
                return true;
            }
    }
    return std::ranges::any_of(groups_,
                               [&action](const auto &group) { return group->ProcessAction(action); });
}

void OptionsPanel::RefreshTexts()
{
    const OptionTextSet &text = Options(*texts_);
    SetCaption(theme_->Fonts(), *title_, std::wstring(text.title));
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        const std::wstring name(texts_->Get(sections_[i].title.textKey));
        SetCaption(theme_->Fonts(), *sections_[i].headerLabel, name);
        SetCaption(theme_->Fonts(), *sections_[i].railLabel, name);
        tooltip_.Set(*sections_[i].railButton, {name});
    }
    tooltip_.Set(*close_, ui_kit::Hint(L"", std::wstring(texts_->Get("Keys.escape"))));
    for (const auto &group : groups_)
        group->Refresh();
    RefreshStatus();
    RefreshRail();
    optionRevision_ = options_->Revision();
    volumeRevision_ = options_->VolumeRevision();
    themeRevision_ = theme_->Revision();
    ++fullRefreshes_;
}

void OptionsPanel::ShowMissingSongsFolders(const std::span<const std::filesystem::path> folders)
{
    if (std::ranges::equal(folders, missingSongsFolders_))
        return;
    missingSongsFolders_.assign(folders.begin(), folders.end());
    RefreshTexts();
}

std::optional<NodeId> OptionsPanel::TakeFocusRequest() noexcept
{
    for (const auto &group : groups_)
        if (const auto field = group->TakeFocusRequest())
            return field;
    return std::nullopt;
}

std::optional<std::filesystem::path> OptionsPanel::PickFolder(const std::wstring &title)
{
    if (folderPicker_)
        return folderPicker_();
    auto chosen = AskForFolder(title);
    if (auto *folder = std::get_if<std::optional<std::filesystem::path>>(&chosen))
        return std::move(*folder);
    status_ = OptionsStatus::InvalidInput;
    statusDetail_ = "Unable to open the folder dialog (" + std::to_string(std::get<long>(chosen)) + ").";
    RefreshStatus();
    return std::nullopt;
}

bool OptionsPanel::Save(const OptionValues &candidate)
{
    auto failed = options_->Save(candidate);
    status_ = failed ? OptionsStatus::SaveFailed : OptionsStatus::None;
    statusDetail_ = std::move(failed).value_or(std::string{});
    return status_ == OptionsStatus::None;
}

std::wstring OptionsPanel::StatusText(bool &error) const
{
    const auto &text = Options(*texts_);
    std::wstring value;
    error = status_ != OptionsStatus::None;
    if (status_ == OptionsStatus::SaveFailed)
        value = text.saveError;
    else if (status_ == OptionsStatus::AudioFailed)
        value = text.audioError;
    else if (status_ == OptionsStatus::WindowFailed)
        value = text.windowError;
    else if (status_ == OptionsStatus::InvalidInput)
        value = text.inputError;
    else
    {
        // Without a failure the first group's notice shows (Audio's fallback output, driver or restart).
        for (const auto &group : groups_)
        {
            value = group->Notice();
            if (!value.empty())
                break;
        }
    }
    if (!statusDetail_.empty())
        value += L"\n" + WideText(statusDetail_);
    if (const auto &warning = options_->LoadWarning())
    {
        if (!value.empty())
            value += L"\n";
        value += std::wstring(text.loadWarning) + L"\n" + WideText(*warning);
    }
    return value;
}

void OptionsPanel::RefreshStatus()
{
    bool error = false;
    const auto value = WrapText(StatusText(error), 13, StatusTextWidth);
    SetCaption(theme_->Fonts(), *statusLabel_, value);
    const auto colour = error ? ui_colors::theme::Danger : WarningColor;
    ui_node::Require<TextVisualComponent>(*statusLabel_).SetTextColor(colour);
    SetPanelColor(*statusBar_, colour);
    TintIcon(*statusIcon_, colour);
    const auto lines = 1 + std::ranges::count(value, L'\n');
    footerHeight_ = value.empty() ? 0.0F
                                  : std::max(FooterMinimumHeight, 36.0F + StatusLineHeight * static_cast<float>(lines));
    footer_->SetVisible(!value.empty());
    LayoutFooter();
    for (const auto &group : groups_)
        group->OnStatusChanged();
    UpdateContentLayout();
}

void OptionsPanel::LayoutFooter()
{
    const float height = std::max(footerHeight_, FooterMinimumHeight);
    footer_->SetBounds({BodyLeft, 0, BodyWidth, height});
    footerRule_->SetBounds(TopLeft({0, 0, BodyWidth, 1}, height));
    statusBar_->SetBounds(TopLeft({24, 10, 3, height - 24}, height));
    statusIcon_->SetBounds(TopLeft({36, 16, 18, 18}, height));
    statusLabel_->SetBounds(TopLeft({62, 16, StatusTextWidth, height - 30}, height));
}

bool OptionsPanel::IsVisible() const noexcept
{
    return targetOpen_ || animationProgress_ > 0.0F;
}

float OptionsPanel::SlideShare() const noexcept
{
    return animationProgress_ * animationProgress_ * (3.0F - 2.0F * animationProgress_);
}

float OptionsPanel::ScreenShift() const noexcept
{
    return PanelWidth * ScreenShiftShare * SlideShare();
}

void OptionsPanel::ApplyAnimationPosition()
{
    const float share = SlideShare();
    panel_->SetBounds({-PanelWidth * (1.0F - share), -PanelHeight * 0.5F, PanelWidth, PanelHeight});
    // The dim fades with the slide over the whole Canvas; it takes presses only while the drawer is open.
    const Size screen = canvas_->LogicalSize();
    dim_->SetBounds({0, -screen.height * 0.5F, screen.width, screen.height});
    SetPanelColor(*dim_, ui_colors::Faded(ScreenDim, share));
    dim_->SetEnabled(targetOpen_);
    dim_->SetVisible(IsVisible());
}

void OptionsPanel::ApplyScrollOffset(Visual2DInputRouter &inputRouter)
{
    UpdateContentLayout();
    inputRouter.InvalidateHitTest();
}

void OptionsPanel::ScrollBodyBy(const float delta, Visual2DInputRouter &inputRouter)
{
    static_cast<void>(View().ScrollBy(delta));
    heldSection_.reset();
    ApplyScrollOffset(inputRouter);
}

void OptionsPanel::FollowScroll(Visual2DInputRouter &inputRouter)
{
    if (View().Revision() == followedRevision_)
        return;
    heldSection_.reset();
    ApplyScrollOffset(inputRouter);
}

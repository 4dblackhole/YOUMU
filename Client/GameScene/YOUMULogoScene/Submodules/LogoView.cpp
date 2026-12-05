#include "LogoView.h"
#include "App/AssetPaths.h"
#include "LogoStyle.h"
#include "Texts/GameScene/YOUMULogoScene/LogoTexts.h"
using namespace PhantomCore;

using namespace logo_ui;

LogoView::LogoView(ScreenVisual2DManager &screenVisuals, TextCatalog &texts, OptionSettings &options,
                   SkinSetSelection &skin, const UiTheme &theme) noexcept
    : screenVisuals_(screenVisuals), texts_(texts), settings_(options), skin_(skin), theme_(theme),
      player_(screenVisuals, skin, theme.Fonts())
{
}

void LogoView::Initialize(const EngineServices &services)
{
    width_ = services.windowWidth;
    height_ = services.windowHeight;
    textInput_ = services.textInput;

    // FixedHeight keeps the title measured against a 720-unit vertical
    // reference while expanding the logical width for wider screens.
    canvasHandle_ = screenVisuals_.CreateOwnedCanvas(
        {{1280.0F, 720.0F}, CanvasScaleMode::FixedHeight});
    auto *const canvas = canvasHandle_.Get();
    if (canvas == nullptr)
    {
        throw std::runtime_error("Failed to create the logo screen Canvas.");
    }

    nodes_.emplace(CreateNodes(*canvas));
    SetSelectedMenuItem(GameStartIndex);
    player_.Create(nodes_->board);
    skinRevision_.reset();
    RefreshSkinImages();
    options_.emplace(*canvas, services.audio, texts_, settings_, skin_, theme_, services.windowControl,
                     &screenVisuals_);
    tooltip_.emplace(*canvas, theme_.Fonts());
    ApplyTexts();
    UpdateLayout();
}

void LogoView::BeginScene()
{
    RefreshSkinImages();
    if (textRevision_ != texts_.Revision())
    {
        ApplyTexts();
    }
    static_cast<void>(canvasHandle_.SetVisible(true));
}

void LogoView::EndScene() noexcept
{
    if (nodes_)
    {
        tooltip_->Hide();
        nodes_->canvas.Overlays().CloseAll();
        keyboard_.Reset();
    }
    static_cast<void>(canvasHandle_.SetVisible(false));
}

void LogoView::SetPlayer(const TitlePlayerDisplay &display)
{
    player_.SetDisplay(display);
}

LogoCommand LogoView::Update(const InputState &rawInput, const double deltaSeconds)
{
    command_ = {};
    if (!nodes_)
        return command_;
    // While an open drop-down list holds the keyboard the routers give it the keys and the wheel (ProcessPointer
    // takes rawInput); the screen keeps updating, its own handlers without them.
    std::optional<InputState> keyless;
    if (nodes_->canvas.Overlays().KeyboardScope().has_value())
        keyless.emplace(rawInput.WithoutKeysOrWheel());
    const InputState &input = keyless ? *keyless : rawInput;
    RefreshSkinImages();
    if (textRevision_ != texts_.Revision())
        ApplyTexts();
    options_->Update(deltaSeconds);
    AnimateFeathers(deltaSeconds);
    const bool controlDown =
        input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    if (!options_->OwnsKeyboard() && controlDown && input.WasKeyPressed(static_cast<std::uint16_t>('O')))
        options_->Toggle();
    ProcessPointer(rawInput);
    tooltip_->Update(deltaSeconds, input, inputRouter_.HoveredNode().value_or(NodeId{}), !options_->IsVisible());
    if (options_->ProcessInput(input, canvasPointer_, inputRouter_.HoveredNode().value_or(NodeId{}), inputRouter_))
    {
        player_.CancelSeek();
        // The drawer took this frame's input; only its own actions (a list's choice among them) still count.
        for (const Action &action : nodes_->canvas.TakeActions())
            static_cast<void>(ApplyOptionsAction(action));
        return command_;
    }
    const bool handled = ApplyMenuActions();
    if (options_->IsVisible())
    {
        player_.CancelSeek();
        return command_;
    }
    if (auto seek = player_.ProcessSeekPointer(input, canvasPointer_, inputRouter_.HoveredNode().value_or(NodeId{})))
        command_.player = seek;
    UpdateSelectionFromPointer(input);
    if (!handled)
        HandleKeyboard(input);
    return command_;
}

void LogoView::OnResize(const std::uint32_t width, const std::uint32_t height)
{
    width_ = width;
    height_ = height;
    if (!nodes_)
        return;
    UpdateLayout();
    inputRouter_.InvalidateHitTest();
}

void LogoView::Shutdown() noexcept
{
    if (nodes_)
        inputRouter_.Reset(nodes_->canvas);
    keyboard_.Reset();
    textInput_ = nullptr;
    // Everything on the Canvas is forgotten before its tree is destroyed.
    tooltip_.reset();
    options_.reset();
    player_.Reset();
    canvasPointer_.reset();
    nodes_.reset();
    canvasHandle_.Reset();
}

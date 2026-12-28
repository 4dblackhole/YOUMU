#include "TaikoResultView.h"
#include "TaikoResultBatchVisual.h"
#include "Presentation/NodeParts.h"
#include "Presentation/RankName.h"
#include "App/AssetPaths.h"
#include "Judgement/AccuracyScore.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiFonts.h"
#include "Texts/GameScene/ResultScene/ResultTexts.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <variant>

using namespace PhantomCore;

using namespace taiko_result_ui::layout;

namespace
{
    // The skin image of a rank names it by its identifier, which the text table's letters never change.
    std::wstring RankImageKey(const AccuracyScore accuracy)
    {
        const auto id = RankId(accuracy);
        return L"Rank." + std::wstring(id.begin(), id.end());
    }
    constexpr Color White{1, 1, 1, 1};
    // The export progress inside its button's bounds.
    constexpr ExportProgressView::Layout ExportLayout{18, 15, 62, 58, 40};
} // namespace

TaikoResultView::TaikoResultView(const TaikoPlayResult &result, ScreenVisual2DManager &visuals,
                                 const TextCatalog &texts, const SkinSetSelection &skin, const UiTheme &theme,
                                 ResultViewContext context)
    : result_(result), visuals_(visuals), texts_(texts), skin_(skin), theme_(theme),
      context_(std::move(context))
{
}
TaikoResultView::~TaikoResultView()
{
    Shutdown();
}
void TaikoResultView::LoadAssets()
{
    const auto skin = [this](const std::wstring_view key)
    { return LeaseSkinImage(*visuals_, *skin_, Result(*skin_, key)); };
    const auto icon = [this](const std::wstring_view key)
    { return LeaseSkinImage(*visuals_, *skin_, Common(*skin_, key)); };
    images_.sky = skin(L"Background.Sky");
    images_.leftScrim = skin(L"Panels.Left");
    images_.rightScrim = skin(L"Panels.Right");
    images_.banner = skin(L"Banner");
    images_.bottomBar = skin(L"BottomBar");
    images_.modeBadge = skin(L"ModeBadge");
    images_.modeIcon = skin(L"Mode.Taiko");
    images_.rankRing = skin(L"Rank.Ring");
    images_.rankImage = skin(RankImageKey(result_.summary.accuracy));
    images_.options = {skin(L"Options.Tile"),       skin(L"Options.Accelerate"),
                       skin(L"Options.Mirror"),     skin(L"Options.Random"),
                       skin(L"Options.JudgeLevel"), skin(L"Options.ScrollSpeed"),
                       skin(L"Options.IgnoreScrollEffects"), skin(L"Options.MaxStrokes")};
    images_.backIcon = icon(L"Icons.arrow-left");
    images_.exportIcon = icon(L"Icons.download");
    images_.cancelIcon = icon(L"Icons.x");
    images_.replayIcon = icon(L"Icons.film");
    images_.retryIcon = icon(L"Icons.retry");
    images_.creatorIcon = icon(L"Icons.pencil");
    images_.chartBackground.Reset();
    chartBackgroundSize_.reset();
    if (context_.backgroundPath)
    {
        // A background that does not load is left out and the result keeps the skin sky. The view leases the
        // chart's picture, so it leaves with the result screen.
        auto leased = visuals_->TryLeaseImage(*context_.backgroundPath);
        if (auto *const found = std::get_if<ImageLease>(&leased))
            if (const auto size = DrawableImageSize(*visuals_, found->Get()))
            {
                images_.chartBackground = std::move(*found);
                chartBackgroundSize_ = *size;
            }
    }
}
void TaikoResultView::Initialize(const EngineServices &services)
{
    window_.Borrow(services.window);
    // The Canvas takes the registry's viewport, which follows the window.
    canvasHandle_ = visuals_->CreateOwnedCanvas({{ReferenceWidth, Height}, CanvasScaleMode::FixedHeight});
    canvas_ = Borrowed<Visual2DCanvas>(&ui_node::RequireCanvas(canvasHandle_));
    tooltip_.emplace(*canvas_, theme_->Tooltip());
    LoadAssets();
    Build();
}
Visual2DNode &TaikoResultView::Label(Visual2DNode &root, Rect designBounds, std::wstring text, TextStyle style)
{
    auto font = theme_->Fonts().Text(text);
    auto &label = CreateLabel(root, Bounds(designBounds), std::move(text), "Result.Label");
    auto &component = *label.GetComponent<TextVisualComponent>();
    component.SetFont(std::move(font));
    component.SetFontSize(style.size);
    component.SetFontWeight(style.weight);
    component.SetTextColor(style.color);
    component.SetHorizontalAlignment(style.alignment);
    label.SetClipRect({0, 0, designBounds.width, designBounds.height});
    return label;
}
Visual2DNode &TaikoResultView::NumberLabel(Visual2DNode &root, Rect designBounds, std::wstring text, TextStyle style,
                                           bool italic)
{
    auto &label = CreateLabel(root, Bounds(designBounds), std::move(text), "Result.Number");
    auto &component = *label.GetComponent<TextVisualComponent>();
    auto face = theme_->Fonts().Number(style.weight, italic);
    component.SetFont(std::move(face.font));
    component.SetFontSize(style.size);
    component.SetFontWeight(face.weight);
    component.SetTextColor(style.color);
    component.SetHorizontalAlignment(style.alignment);
    // Italic digits lean past their advance box, so numbers are not clipped.
    return label;
}
Visual2DNode &TaikoResultView::Fill(Visual2DNode &root, Rect designBounds, Color color, std::string name)
{
    auto &panel = CreatePanel(root, Bounds(designBounds), std::move(name));
    auto &visual = *panel.GetComponent<SpriteVisualComponent>();
    visual.SetTint(color);
    visual.SetCornerRadius(0);
    return panel;
}
Visual2DNode &TaikoResultView::Image(Visual2DNode &root, Rect designBounds, ImageHandle image, std::string name,
                                     Color tint)
{
    auto &sprite = CreateSprite(root, Bounds(designBounds), image, std::move(name));
    sprite.GetComponent<SpriteVisualComponent>()->SetTint(tint);
    return sprite;
}
Visual2DNode &TaikoResultView::Button(Visual2DNode &root, Rect designBounds, std::string name, std::wstring title,
                                      float fontSize, Color textColor, ImageHandle icon, float contentLeft)
{
    auto &button = CreateButton(root, Bounds(designBounds), L"", std::move(name));
    auto &sprite = *button.GetComponent<SpriteVisualComponent>();
    VisualStyle style;
    // The skin supplies the shape; a disabled button keeps it at 40%.
    style.normal = style.hovered = style.pressed = White;
    style.disabled = {1, 1, 1, .4F};
    sprite.SetStyle(style);
    sprite.SetCornerRadius(0);
    const auto key = button.Name().substr(std::string_view("Result.").size()) + "Button";
    BindSkinImage(button, *visuals_, *skin_, "Result", key);
    constexpr float iconSize = 18, gap = 8;
    auto &glyph = CreateSprite(button, {contentLeft, (designBounds.height - iconSize) * 0.5F, iconSize, iconSize}, icon,
                               "Result.ButtonIcon");
    glyph.GetComponent<SpriteVisualComponent>()->SetTint(textColor);
    const float textLeft = contentLeft + iconSize + gap;
    auto font = theme_->Fonts().Text(title);
    auto &caption = CreateLabel(button, {textLeft, 0, std::max(designBounds.width - textLeft, 1.0F), designBounds.height},
                                std::move(title), "Result.ButtonText");
    auto &text = *caption.GetComponent<TextVisualComponent>();
    text.SetFont(std::move(font));
    text.SetFontSize(fontSize);
    text.SetFontWeight(800);
    text.SetHorizontalAlignment(TextAlignment::Leading);
    text.SetTextColor(textColor);
    return button;
}
void TaikoResultView::BuildBackground()
{
    const auto size = canvas_->LogicalSize();
    auto &anchor = canvas_->AnchorNode(Anchor::Center);
    // Black where the chart BG's offset leaves the screen. Without a chart BG chartBackgroundSize_ is none, so the
    // skin sky fills the screen and covers it.
    auto &backdrop = CreateChartBackdrop(anchor, "Result.Backdrop");
    backdrop.SetZIndex(-11);
    backdropId_ = backdrop.Id();
    auto &sky = CreateSprite(anchor, {},
                             images_.chartBackground ? images_.chartBackground.Get() : images_.sky.Get(), "Result.Sky");
    sky.SetZIndex(-10);
    backgroundId_ = sky.Id();
    LayoutChartBackground(backdrop, sky, {size}, chartBackgroundSize_,
                          {static_cast<float>(context_.backgroundOffsetX), static_cast<float>(context_.backgroundOffsetY)});

    // The 16:9 layout is never squeezed. A narrower screen shows it scaled
    // between top and bottom bands; a screen wider than 32:9 gets side bands.
    auto &frame = canvas_->CreateNode(Anchor::Center, "Result.Letterbox");
    frame.SetZIndex(-5);
    frameId_ = frame.Id();
    const float contentWidth = columns_.width * contentScale_, contentHeight = Height * contentScale_;
    const auto band = [&frame](Rect bounds)
    {
        if (bounds.width <= 0.01F || bounds.height <= 0.01F)
            return;
        auto &panel = CreatePanel(frame, bounds, "Result.LetterboxBand");
        auto &visual = *panel.GetComponent<SpriteVisualComponent>();
        visual.SetTint(ui_colors::theme::Letterbox);
        visual.SetCornerRadius(0);
    };
    const float vertical = (size.height - contentHeight) * 0.5F, horizontal = (size.width - contentWidth) * 0.5F;
    band({-size.width * 0.5F, contentHeight * 0.5F, size.width, vertical});
    band({-size.width * 0.5F, -size.height * 0.5F, size.width, vertical});
    band({-size.width * 0.5F, -contentHeight * 0.5F, horizontal, contentHeight});
    band({contentWidth * 0.5F, -contentHeight * 0.5F, horizontal, contentHeight});
}
void TaikoResultView::Build()
{
    router_.Reset(*canvas_);
    exportView_.Release();
    // Rebuilt controls get new nodes, so their hints are registered again below.
    tooltip_->Clear();
    for (const auto id : {contentId_, backdropId_, backgroundId_, frameId_})
        if (id)
            static_cast<void>(canvas_->RemoveNode(id));
    images_.drawnOnce.clear(); // After the nodes that showed them.
    tooltipId_ = 0;
    hoveredSlice_.reset();
    const auto logical = canvas_->LogicalSize();
    const float contentWidth = std::clamp(logical.width, ReferenceWidth, MaximumWidth);
    contentScale_ = std::min(logical.width / contentWidth, 1.0F);
    columns_ = ColumnsFor(contentWidth);
    contentOrigin_ = {-contentWidth * contentScale_ * 0.5F, -Height * contentScale_ * 0.5F};
    BuildBackground();
    auto &root = canvas_->CreateNode(Anchor::Center, "Result.Content");
    root.SetBounds({0, 0, contentWidth, Height});
    root.SetPivot({.5F, .5F});
    root.Transform().SetScale(contentScale_, contentScale_, 1);
    contentId_ = root.Id();
    // White scrims keep text and graphs readable over the chart BG.
    Image(root, {0, 0, 460, Height}, images_.leftScrim.Get(), "Result.LeftScrim");
    const float rightScrimWidth = contentWidth * 0.4F;
    Image(root, {contentWidth - rightScrimWidth, 0, rightScrimWidth, Height}, images_.rightScrim.Get(),
          "Result.RightScrim");
    BuildSongBanner(root);
    BuildSummary(root);
    BuildHero(root);
    BuildGraphs(root);
    if (context_.showsActions)
        BuildActions(root);
    textRevision_ = texts_->Revision();
    router_.InvalidateHitTest();
}
float TaikoResultView::PixelsPerUnit() const noexcept
{
    return canvas_->PixelScale() * contentScale_;
}
void TaikoResultView::ShowDrawnOnce(Visual2DNode &root, const Rect area, std::vector<RectanglePrimitive> rectangles,
                                    std::string name)
{
    if (rectangles.empty())
        return;
    // The image covers whole pixels of the window, so each of its pixels is shown as it was drawn: the area grows to the
    // pixels it touches. The root's corner is measured from the window's corner, from the bottom like the Canvas.
    const float scale = PixelsPerUnit();
    const auto logical = canvas_->LogicalSize();
    const Point corner{(logical.width * 0.5F + contentOrigin_.x) * canvas_->PixelScale(),
                       (logical.height * 0.5F + contentOrigin_.y) * canvas_->PixelScale()};
    const float left = std::floor(corner.x + area.x * scale), bottom = std::floor(corner.y + area.y * scale);
    const float width = std::max(std::ceil(corner.x + (area.x + area.width) * scale) - left, 1.0F);
    const float height = std::max(std::ceil(corner.y + (area.y + area.height) * scale) - bottom, 1.0F);
    const Rect covered{(left - corner.x) / scale, (bottom - corner.y) / scale, width / scale, height / scale};

    Visual2DCanvas picture{{covered.width, covered.height}};
    picture.SetViewportSize({width, height});
    auto &parts = picture.CreateNode(Anchor::BottomLeft, name);
    parts.SetBounds({-covered.x, -covered.y, covered.width, covered.height});
    parts.AddComponent<taiko_result_ui::RectangleBatchVisual>(rectangles);
    auto drawn = visuals_->LeaseCanvasImage(picture, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    if (auto *const image = std::get_if<ImageLease>(&drawn); image != nullptr && *image)
    {
        CreateSprite(root, covered, image->Get(), std::move(name)).GetComponent<SpriteVisualComponent>()->SetTint(White);
        images_.drawnOnce.push_back(std::move(*image));
        return;
    }
    auto &direct = root.CreateChild(std::move(name));
    direct.SetSize({columns_.width, Height});
    direct.AddComponent<taiko_result_ui::RectangleBatchVisual>(std::move(rectangles));
}
void TaikoResultView::BuildActions(Visual2DNode &root)
{
    const auto &text = Result(*texts_);
    const float width = columns_.width;
    Image(root, {0, Height - BottomBarHeight, width, BottomBarHeight}, images_.bottomBar.Get(), "Result.BottomBar");
    // Back sits in the bottom-left corner; Retry is the single primary action and
    // rises above the bar at the bottom-right; Replay is a text button beside it.
    auto &back = Button(root, {0, Height - BottomBarHeight, 136, BottomBarHeight}, "Result.Back",
                        std::wstring(text.back), 17, White, images_.backIcon.Get(), 30);
    backId_ = back.Id();
    Hint(back, ui_kit::Hint(L"", texts_->Format("Keys.eitherFormat", texts_->Get("Keys.escape"),
                                                 texts_->Get("Keys.enter"))));
    constexpr float retryWidth = 240, retryHeight = 84, replayWidth = 125;
    auto &replay = Button(root, {width - retryWidth - replayWidth, Height - BottomBarHeight, replayWidth, BottomBarHeight},
                          "Result.Replay", std::wstring(text.replay), 16,
                          {BrandText.red, BrandText.green, BrandText.blue, context_.canReplay ? 1.0F : .4F},
                          images_.replayIcon.Get(), 23);
    // A result without a replay keeps the button, disabled.
    replay.SetEnabled(context_.canReplay);
    for (const auto &child : replay.Children())
        child->SetEnabled(context_.canReplay);
    replayId_ = replay.Id();
    constexpr float exportWidth = 164;
    BuildExport(root, {width - retryWidth - replayWidth - exportWidth, Height - BottomBarHeight, exportWidth, BottomBarHeight});
    auto &retry = Button(root, {width - retryWidth, Height - retryHeight, retryWidth, retryHeight}, "Result.Retry",
                         std::wstring(text.retry), 22, White, images_.retryIcon.Get(), 82);
    retry.SetEnabled(context_.canRetry);
    for (const auto &child : retry.Children())
        child->SetEnabled(context_.canRetry);
    retryId_ = retry.Id();
}
void TaikoResultView::BuildExport(Visual2DNode &root, const Rect bounds)
{
    constexpr Color On = BrandText, Off{BrandText.red, BrandText.green, BrandText.blue, .4F};
    auto &button = Button(root, bounds, "Result.Export", std::wstring(texts_->Get("Result.exportMp4")), 16,
                          context_.canExport ? On : Off, images_.exportIcon.Get(), 23);
    // A result without a replay keeps the button, disabled.
    button.SetEnabled(context_.canExport);
    for (const auto &child : button.Children())
        child->SetEnabled(context_.canExport);
    exportId_ = button.Id();

    exportView_.Create(root, theme_->Fonts(), ExportLayout, images_.cancelIcon.Get(), "Result.ExportProgress");
    exportView_.SetBounds(Bounds(bounds));
    ShowExport(exportProgress_);
}
void TaikoResultView::ShowExport(const std::optional<double> progress)
{
    const bool swapped = exportProgress_.has_value() != progress.has_value();
    exportProgress_ = progress;
    auto *const button = canvas_.Get() ? canvas_->FindNode(exportId_) : nullptr;
    if (button == nullptr)
        return;
    button->SetVisible(!progress);
    exportView_.Show(progress, *texts_);
    if (swapped)
        router_.InvalidateHitTest();
}
void TaikoResultView::Hint(Visual2DNode &node, TooltipContent text)
{
    if (node.GetComponent<RectangleCollider2DComponent>() == nullptr)
        node.AddComponent<RectangleCollider2DComponent>();
    if (node.GetComponent<PointerReceiverComponent>() == nullptr)
        node.AddComponent<PointerReceiverComponent>();
    tooltip_->Set(node, std::move(text));
}
void TaikoResultView::SetVisible(bool visible) noexcept
{
    if (!visible && tooltip_)
        tooltip_->Hide();
    static_cast<void>(canvasHandle_.SetVisible(visible));
}
void TaikoResultView::ProcessPointer(const InputState &input)
{
    const auto position = input.IsMouseInsideWindow()
                              ? MapScreenPointer({static_cast<float>(input.MousePositionX()),
                                                     static_cast<float>(input.MousePositionY())},
                                                    window_.Pixels(), *canvas_)
                              : std::nullopt;
    PointerInput pointer;
    pointer.available = position.has_value();
    pointer.position = position.value_or(Point{});
    pointer.leftButtonDown = input.IsMouseButtonDown(MouseButton::Left);
    pointer.leftButtonPressed = input.WasMouseButtonPressed(MouseButton::Left);
    pointer.leftButtonReleased = input.WasMouseButtonReleased(MouseButton::Left);
    router_.Process(*canvas_, pointer);
    UpdateRingTooltip(position);
}
std::optional<ResultCommand::Any> TaikoResultView::Update(const InputState &input, const double deltaSeconds)
{
    if (!canvas_)
        return std::nullopt;
    if (textRevision_ != texts_->Revision())
        Build();
    PlaceAccuracyPercent();
    ProcessPointer(input);
    tooltip_->Update(deltaSeconds, input, router_.HoveredNode());
    for (const auto &action : canvas_->TakeActions())
    {
        if (action.Type() != ActionType::Clicked)
            continue;
        if (action.source == backId_)
            return ResultCommand::Back{};
        if (action.source == retryId_ && context_.canRetry)
            return ResultCommand::Retry{};
        if (action.source == replayId_ && context_.canReplay)
            return ResultCommand::Replay{};
        if (action.source == exportId_ && context_.canExport)
            return ResultCommand::Export{};
        if (exportView_.IsCancel(action.source))
            return ResultCommand::CancelExport{};
    }
    if (input.WasKeyPressed(VK_ESCAPE) || input.WasKeyPressed(VK_RETURN))
        return ResultCommand::Back{};
    return std::nullopt;
}
void TaikoResultView::OnResize(std::uint32_t width, std::uint32_t height)
{
    if (width == 0 || height == 0)
        return;
    if (canvas_.Get())
    {
        canvas_->SetViewportSize({static_cast<float>(width), static_cast<float>(height)});
        Build();
    }
}
void TaikoResultView::Shutdown() noexcept
{
    window_.Release();
    exportView_.Release();
    if (canvas_.Get())
        router_.Reset(*canvas_);
    tooltip_.reset();
    contentId_ = backId_ = retryId_ = replayId_ = exportId_ = backdropId_ = backgroundId_ = frameId_ = tooltipId_ = 0;
    accuracyNumberId_ = accuracyPercentId_ = 0;
    percentPlacedFor_.reset();
    canvas_.Reset();
    canvasHandle_.Reset();
    // The nodes that drew the images are gone.
    images_ = {};
}

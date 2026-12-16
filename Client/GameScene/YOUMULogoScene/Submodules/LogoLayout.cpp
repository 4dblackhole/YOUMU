#include "App/AssetPaths.h"
#include "LogoStyle.h"
#include "LogoView.h"
#include "Presentation/SkinVisualComponent.h"
#include "Texts/GameScene/YOUMULogoScene/LogoTexts.h"
#include <cmath>
using namespace PhantomCore;

using namespace logo_ui;

namespace
{
    [[nodiscard]] ImageLease SkinImage(ScreenVisual2DManager &visuals, const SkinSetSelection &skin, const char *key)
    {
        return LeaseSkinImage(visuals, skin, skin.Image("Logo", key));
    }
} // namespace

std::optional<std::size_t> LogoView::Nodes::MenuItemOf(const NodeId id) const noexcept
{
    for (std::size_t index = 0; index < menuButtons.size(); ++index)
        if (menuButtons[index].get().Id() == id)
            return index;
    return std::nullopt;
}

LogoView::Nodes LogoView::CreateNodes(Visual2DCanvas &canvas) const
{
    // The board holds the 16:9-or-wider arrangement; it is scaled as a whole on narrower screens.
    auto &board = canvas.CreateNode(Anchor::Center, "YOUMU.Title");
    board.SetPivot({0.5F, 0.5F});
    board.SetSize(ReferenceSize);
    auto &background =
        CreatePanel(board, {0.0F, 0.0F, ReferenceSize.width, ReferenceSize.height}, "YOUMU.LogoBackground");
    auto &sky = ui_node::Require<SpriteVisualComponent>(background);
    sky.SetTint(ui_colors::sky::Background);
    sky.SetCornerRadius(0.0F);
    background.SetZIndex(-1);

    // Only feathers drift across the sky; there are no clouds.
    const auto feather = [&board]() -> Visual2DNode & {
        auto &node = CreateSprite(board, {0.0F, 0.0F, FeatherSize.width, FeatherSize.height}, {}, "YOUMU.Feather");
        ui_node::Require<SpriteVisualComponent>(node).SetTint(ui_colors::White);
        node.SetZIndex(0);
        return node;
    };
    auto &frame = canvas.CreateNode(Anchor::Center, "YOUMU.Letterbox");
    frame.SetZIndex(5);
    const auto band = [&frame]() -> Visual2DNode & {
        auto &node = CreatePanel(frame, {}, "YOUMU.LetterboxBand");
        auto &visual = ui_node::Require<SpriteVisualComponent>(node);
        visual.SetTint(ui_colors::theme::Letterbox);
        visual.SetCornerRadius(0.0F);
        node.SetVisible(false);
        return node;
    };
    const auto text = Logo(*texts_);
    const auto item = [&](const std::size_t index, const char *name) -> Visual2DNode & {
        auto &button = CreateButton(board, {}, std::wstring(text.menu[index]), name);
        button.SetZIndex(10);
        auto &caption = ui_node::Require<TextVisualComponent>(button);
        caption.SetFontSize(20.0F);
        caption.SetFontWeight(800);
        caption.SetHorizontalAlignment(TextAlignment::Center);
        return button;
    };
    const std::array<Nodes::NodeRef, 7> feathers{feather(), feather(), feather(), feather(),
                                                 feather(), feather(), feather()};
    const std::array<Nodes::NodeRef, 4> letterbox{band(), band(), band(), band()};
    const std::array<Nodes::NodeRef, MenuItems> menu{item(GameStartIndex, "YOUMU.GameStart"),
                                                     item(EditorIndex, "YOUMU.Editor"),
                                                     item(OptionIndex, "YOUMU.Option"), item(ExitIndex, "YOUMU.Exit")};
    // The gold feather sits inside the chosen item, at its left.
    auto &cursor =
        CreateSprite(board, {0.0F, 0.0F, CursorSize.width, CursorSize.height}, {}, "YOUMU.SelectionCursor");
    ui_node::Require<SpriteVisualComponent>(cursor).SetTint(ui_colors::White);
    cursor.SetZIndex(11);
    return {canvas, board, background, feathers, letterbox, menu, cursor};
}

void LogoView::RefreshSkinImages()
{
    const auto revision = skin_->Revision();
    if (revision == skinRevision_ || !nodes_)
        return;
    // The new images go on the nodes before the previous ones end.
    SkinImages images{SkinImage(*screenVisuals_, *skin_, "Background"), SkinImage(*screenVisuals_, *skin_,
                                                                                  "Sky.Feather"),
                      SkinImage(*screenVisuals_, *skin_, "SelectionCursor")};
    auto &sky = ui_node::Require<SpriteVisualComponent>(*nodes_->background);
    const auto background = images.background.Get();
    sky.SetImage(background);
    // An authored sky keeps its own colours; without one the flat sky colour remains.
    sky.SetTint(background ? ui_colors::White : ui_colors::sky::Background);
    const auto feather = images.feather.Get();
    for (Visual2DNode &node : nodes_->feathers)
    {
        ui_node::Require<SpriteVisualComponent>(node).SetImage(feather);
        node.SetVisible(static_cast<bool>(feather));
    }
    ui_node::Require<SpriteVisualComponent>(*nodes_->selectionCursor)
        .SetImage(images.cursor.Get());
    for (Visual2DNode &button : nodes_->menuButtons)
        button.GetComponent<SkinVisualComponent>()->Update(0);
    skinImages_ = std::move(images);
    skinRevision_ = revision;
}

void LogoView::ApplyTexts()
{
    const auto &text = Logo(*texts_);
    const auto hint = [this](const Visual2DNode *node, TooltipContent value) {
        if (node != nullptr)
            tooltip_->Set(*node, std::move(value));
    };
    hint(player_.PlayButton(), ui_kit::Hint(std::wstring(texts_->Get("Tooltips.playPause")), L"Space"));
    hint(player_.StopButton(), {std::wstring(texts_->Get("Tooltips.stop"))});
    hint(player_.NextButton(), ui_kit::Hint(std::wstring(texts_->Get("Tooltips.nextSong")), L"→"));
    for (std::size_t index = 0; index < MenuItems; ++index)
    {
        auto &component = ui_node::Require<TextVisualComponent>(nodes_->menuButtons[index]);
        component.SetText(std::wstring(text.menu[index]));
        component.SetFont(theme_->Fonts().Text(text.menu[index]));
    }
    options_->RefreshTexts();
    textRevision_ = texts_->Revision();
}

void LogoView::ShiftBoard()
{
    auto &board = *nodes_->board;
    const float shift = options_->ScreenShift();
    if (board.Position().x == shift)
        return;
    board.SetPosition({shift, 0.0F});
    inputRouter_.InvalidateHitTest();
}

void LogoView::UpdateLayout()
{
    const Size logical = nodes_->canvas->LogicalSize();
    const TitleFrame frame = CalculateFrame(logical.width);
    auto &board = *nodes_->board;
    board.SetSize({frame.width, ReferenceSize.height});
    board.SetPosition({options_->ScreenShift(), 0.0F});
    board.Transform().SetScale(frame.scale, frame.scale, 1.0F);
    nodes_->background->SetBounds({0.0F, 0.0F, frame.width, ReferenceSize.height});
    LayoutMenu();
    player_.Layout(board.NodeSize(), frame.scale * nodes_->canvas->PixelScale());

    const float contentWidth = frame.width * frame.scale, contentHeight = ReferenceSize.height * frame.scale;
    const float vertical = (logical.height - contentHeight) * 0.5F, horizontal = (logical.width - contentWidth) * 0.5F;
    const std::array<Rect, 4> bands{Rect{-logical.width * 0.5F, contentHeight * 0.5F, logical.width, vertical},
                                    Rect{-logical.width * 0.5F, -logical.height * 0.5F, logical.width, vertical},
                                    Rect{-logical.width * 0.5F, -contentHeight * 0.5F, horizontal, contentHeight},
                                    Rect{contentWidth * 0.5F, -contentHeight * 0.5F, horizontal, contentHeight}};
    for (std::size_t i = 0; i < bands.size(); ++i)
    {
        const bool visible = bands[i].width > 0.01F && bands[i].height > 0.01F;
        Visual2DNode &band = nodes_->letterbox[i];
        band.SetVisible(visible);
        if (visible)
            band.SetBounds(bands[i]);
    }
}

void LogoView::LayoutMenu()
{
    const Size board = nodes_->board->NodeSize();
    // The resting items are centred on the board; the chosen one slides right from there.
    const float left = (board.width - MenuButton.width) * 0.5F + MenuCenterOffsetX;
    for (std::size_t i = 0; i < MenuItems; ++i)
    {
        const bool selected = i == selectedMenuIndex_;
        const Rect bounds{left + (selected ? SelectedShift : 0.0F), MenuTop + MenuPitch * static_cast<float>(i),
                          MenuButton.width, MenuButton.height};
        nodes_->menuButtons[i].get().SetBounds(TopLeft(bounds, board.height));
        if (selected)
            nodes_->selectionCursor->SetBounds(TopLeft({bounds.x + CursorLeft,
                                                        bounds.y + (bounds.height - CursorSize.height) * 0.5F,
                                                 CursorSize.width, CursorSize.height},
                                                board.height));
    }
}

void LogoView::AnimateFeathers(const double deltaSeconds)
{
    if (!nodes_)
        return;
    featherSeconds_ += deltaSeconds;
    const Size board = nodes_->board->NodeSize();
    const auto &feathers = nodes_->feathers;
    for (std::size_t i = 0; i < feathers.size(); ++i)
    {
        // Each feather falls slowly on its own column and sways sideways; positions follow
        // from elapsed time alone, so a resize or a long frame never makes them jump.
        const auto index = static_cast<float>(i);
        const float column = (index + 0.5F) / static_cast<float>(feathers.size());
        const float speed = 9.0F + 2.5F * static_cast<float>(i % 3);
        const float travel = board.height + FeatherSize.height * 2.0F;
        const float fallen = std::fmod(static_cast<float>(featherSeconds_) * speed + index * 137.0F, travel);
        const float sway = 26.0F * std::sin(static_cast<float>(featherSeconds_) * (0.35F + 0.05F * index) + index * 1.7F);
        feathers[i].get().SetPosition({board.width * column + sway, board.height + FeatherSize.height - fallen});
    }
}

#include "UiAlert.h"
#include "Presentation/SceneWheel.h"
#include "Presentation/NodeParts.h"
#include "Presentation/SkinVisualComponent.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiKit.h"

#include "Contract/ContractFailure.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>
#include <Windows.h>

using namespace PhantomCore;

namespace
{
    // Mock-up geometry (popups.css .modal-alert), in 1280x720 logical units from the panel's top-left.
    constexpr float PaddingTop = 30, PaddingSide = 28, PaddingBottom = 20, Gap = 12, Band = 4;
    constexpr float IconSize = 28, Indent = 40, HeadHeight = 28;
    constexpr float TextLeft = PaddingSide + Indent, BodyWidth = UiAlert::Width - TextLeft - PaddingSide;
    constexpr float TitleSize = 22, MessageSize = 15, MessageLine = 22;
    constexpr float DetailSize = 12, DetailLine = 15, DetailPaddingX = 12, DetailPaddingY = 8, DetailMaximum = 120;
    constexpr float DetailTextWidth = BodyWidth - DetailPaddingX * 2, DetailStripe = 3, DetailWheelStep = DetailLine * 2;
    constexpr float FooterGap = 4, FooterPadding = 16, ButtonHeight = 40, ButtonGap = 8;
    constexpr float ButtonTextSize = 14, PrimaryPadding = 26, ButtonPadding = 16;
    constexpr auto PanelColour = ui_colors::theme::NoticePlate;
    constexpr auto DetailColour = ui_colors::Faded(ui_colors::theme::Brand, .06F),
                                                   Transparent = ui_colors::Rgb(0xFFFFFF, 0);
    constexpr auto WarningIcon = ui_colors::theme::SunOnPlate;

    // The top band's colour of each AlertKind, in the enum's order.
    constexpr std::array<Color, 3> BandColours{ui_colors::theme::Danger, ui_colors::theme::Sun, ui_colors::theme::Brand};
    [[nodiscard]] Color BandColour(const AlertKind kind) noexcept
    {
        return BandColours[static_cast<std::size_t>(kind)];
    }
    [[nodiscard]] Color IconColour(const AlertKind kind) noexcept
    {
        return kind == AlertKind::Warning ? WarningIcon : BandColour(kind);
    }
    [[nodiscard]] constexpr Rect TopLeft(const Rect bounds, const float parentHeight) noexcept
    {
        return {bounds.x, parentHeight - bounds.y - bounds.height, bounds.width, bounds.height};
    }
    Visual2DNode &Fill(Visual2DNode &parent, std::string name, const Color colour)
    {
        auto &node = CreateSprite(parent, {}, {}, std::move(name));
        ui_node::PaintSprite(node, colour);
        return node;
    }
    Visual2DNode &Text(Visual2DNode &parent, std::string name)
    {
        return CreateLabel(parent, {}, L"", std::move(name));
    }
    void StyleText(Visual2DNode &node, std::wstring value, const TextFont &font, const float size,
                   const std::uint16_t weight, const Color colour, const TextAlignment alignment)
    {
        auto &text = ui_node::Require<TextVisualComponent>(node);
        if (text.Text() != value)
            text.SetText(std::move(value));
        text.SetFont(font);
        text.SetFontSize(size);
        text.SetFontWeight(weight);
        text.SetTextColor(colour);
        text.SetHorizontalAlignment(alignment);
    }
    [[nodiscard]] float LineCount(const std::wstring_view text) noexcept
    {
        return static_cast<float>(1 + std::ranges::count(text, L'\n'));
    }
    [[nodiscard]] float ButtonWidth(const AlertButton &button, const float textWidth) noexcept
    {
        return textWidth + 2 * (button.primary ? PrimaryPadding : ButtonPadding);
    }
    void CopyToClipboard(const std::wstring &text)
    {
        if (text.empty() || !OpenClipboard(nullptr))
            return;
        static_cast<void>(EmptyClipboard());
        const auto bytes = (text.size() + 1) * sizeof(wchar_t);
        if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes))
        {
            if (void *target = GlobalLock(memory))
            {
                std::memcpy(target, text.c_str(), bytes);
                GlobalUnlock(memory);
                // The clipboard owns the memory once SetClipboardData succeeds.
                if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr)
                    GlobalFree(memory);
            }
            else
                GlobalFree(memory);
        }
        CloseClipboard();
    }
} // namespace

UiAlert::UiAlert(Visual2DCanvas &canvas, const SkinSetSelection &skin, const UiTheme &theme,
                 ScreenVisual2DManager *visuals)
    : skin_(skin), theme_(theme), fonts_(theme.Fonts()), canvas_(canvas), visuals_(visuals),
      modal_(canvas, theme.Dialog(), "Alert")
{
    panel_ = modal_.Panel();
    ui_node::PaintSprite(*panel_, PanelColour);
    band_ = Fill(*panel_, "Alert.Band", BandColour(AlertKind::Error));
    icon_ = CreateSprite(*panel_, {}, {}, "Alert.Icon");
    title_ = Text(*panel_, "Alert.Title");
    message_ = Text(*panel_, "Alert.Message");
    detailBox_ = Fill(*panel_, "Alert.Detail", DetailColour);
    detailLine_ = Fill(*detailBox_, "Stripe", BandColour(AlertKind::Error));
    // The detail scrolls by the wheel in an engine scroll view.
    detailView_ = ui_kit::ScrollView(*detailBox_, {}, ScrollAxis::Vertical, DetailWheelStep, "View");
    detail_ = Text(ui_kit::View(*detailView_).Content(), "Text");
    rule_ = Fill(*panel_, "Alert.Rule", ui_colors::theme::Rule);
}

void UiAlert::MakeButtons()
{
    // The buttons end their borrows before their nodes go.
    std::vector<NodeId> ids;
    for (const auto &button : buttons_)
        ids.push_back(button->Id());
    buttons_.clear();
    for (const NodeId id : ids)
        static_cast<void>(panel_->RemoveChild(id));
    for (std::size_t index = 0; index < content_.buttons.size(); ++index)
    {
        const auto &content = content_.buttons[index];
        const auto &look = content.primary ? theme_->PrimaryButton()
                           : content.left  ? theme_->DangerButton()
                                           : theme_->AlertButton();
        auto &button = ui_kit::Button(look, *panel_, {}, content.label, "Alert.Button" + std::to_string(index));
        buttons_.emplace_back(button);
    }
    // Enter chooses the primary button, Esc the cancel button (or the only one).
    const auto &buttons = content_.buttons;
    const auto primary = std::ranges::find_if(buttons, &AlertButton::primary);
    auto cancel = std::ranges::find_if(buttons, &AlertButton::cancel);
    if (cancel == buttons.end() && buttons.size() == 1)
        cancel = buttons.begin();
    const auto node = [this, &buttons](const auto at) -> std::optional<NodeId> {
        if (at == buttons.end())
            return std::nullopt;
        return buttons_[static_cast<std::size_t>(at - buttons.begin())]->Id();
    };
    modal_.SetKeyButtons(node(primary), node(cancel));
}

void UiAlert::Show(AlertContent content)
{
    if (content.buttons.empty())
        FailContract("An alert needs at least one button.");
    // Open lists, menus and hints close; a dialog open below stays there, under the alert.
    canvas_->Overlays().CloseTier(OverlayTier::Popup);
    canvas_->Overlays().CloseTier(OverlayTier::Hint);
    content_ = std::move(content);
    chosen_.reset();
    keysReady_ = false;

    const auto colour = BandColour(content_.kind);
    ui_node::PaintSprite(*band_, colour);
    ui_node::PaintSprite(*detailLine_, colour);
    // The skin's white line icon, tinted; without the skin it stays out rather than drawing a square.
    const auto *const key = content_.kind == AlertKind::Info ? "Icons.info" : "Icons.alert";
    auto image = visuals_ != nullptr ? LeaseSkinImage(*visuals_, *skin_, skin_->Image("Common", key)) : ImageLease{};
    ui_node::PaintSprite(*icon_, image ? IconColour(content_.kind) : Transparent);
    if (image)
    {
        ui_node::Require<SpriteVisualComponent>(*icon_).SetImage(image.Get());
        iconImage_ = std::move(image);
    }

    StyleText(*title_, content_.title, fonts_->Text(content_.title), TitleSize, 900, ui_colors::theme::Ink,
              TextAlignment::Leading);
    const auto message = WrapText(content_.message, MessageSize, BodyWidth);
    StyleText(*message_, message, fonts_->Text(message), MessageSize, 500, ui_colors::theme::InkSoft,
              TextAlignment::Leading);
    StyleText(*detail_, WrapText(content_.detail, DetailSize, DetailTextWidth),
              UiFonts::Code(), DetailSize, 500, ui_colors::theme::Ink,
              TextAlignment::Leading);
    message_->SetVisible(!content_.message.empty());
    detailBox_->SetVisible(!content_.detail.empty());

    MakeButtons();
    modal_.Open();
    Layout();
    static_cast<void>(ui_kit::View(*detailView_).SetOffset(0));
}

void UiAlert::Hide() noexcept
{
    modal_.Close();
}

bool UiAlert::IsOpen() const noexcept
{
    return modal_.IsOpen();
}

Visual2DNode *UiAlert::ButtonNode(const std::size_t index) const noexcept
{
    return index < buttons_.size() ? buttons_[index].Get() : nullptr;
}

float UiAlert::TextHeight(Visual2DNode &node, const float estimate) const
{
    const auto measured = ui_node::Require<TextVisualComponent>(node).MeasuredSize();
    return measured ? measured->height : estimate;
}

float UiAlert::TextWidth(Visual2DNode &node, const float estimate) const
{
    const auto measured = ui_node::Require<TextVisualComponent>(node).MeasuredSize();
    return measured ? measured->width : estimate;
}

std::vector<float> UiAlert::Measurements() const
{
    std::vector<float> sizes;
    const auto &message = ui_node::Require<TextVisualComponent>(*message_).Text();
    const auto &detail = ui_node::Require<TextVisualComponent>(*detail_).Text();
    sizes.push_back(TextHeight(*message_, LineCount(message) * MessageLine));
    sizes.push_back(TextHeight(*detail_, LineCount(detail) * DetailLine));
    for (std::size_t i = 0; i < content_.buttons.size(); ++i)
        sizes.push_back(TextWidth(*buttons_[i], EstimateTextWidth(content_.buttons[i].label, ButtonTextSize)));
    return sizes;
}

// Top to bottom: head (icon and title), message, detail, a rule, then the buttons. The panel's
// height follows its content and the panel stays centred on the Canvas.
void UiAlert::Layout()
{
    laidOut_ = Measurements();
    const float messageHeight = laidOut_[0], detailHeight = laidOut_[1];
    float y = PaddingTop + HeadHeight;
    float messageTop = 0, detailTop = 0, viewHeight = 0;
    if (!content_.message.empty())
    {
        messageTop = y + Gap;
        y = messageTop + messageHeight;
    }
    if (!content_.detail.empty())
    {
        detailTop = y + Gap;
        viewHeight = std::min(detailHeight, DetailMaximum - DetailPaddingY * 2);
        y = detailTop + viewHeight + DetailPaddingY * 2;
    }
    const float ruleTop = y + Gap + FooterGap, buttonTop = ruleTop + 1 + FooterPadding;
    const float height = buttonTop + ButtonHeight + PaddingBottom;

    modal_.SetPanelSize({Width, height});
    band_->SetBounds(TopLeft({0, 0, Width, Band}, height));
    icon_->SetBounds(TopLeft({PaddingSide, PaddingTop, IconSize, IconSize}, height));
    title_->SetBounds(TopLeft({TextLeft, PaddingTop, BodyWidth, HeadHeight}, height));
    message_->SetBounds(TopLeft({TextLeft, messageTop, BodyWidth, messageHeight}, height));

    const float boxHeight = viewHeight + DetailPaddingY * 2;
    detailBox_->SetBounds(TopLeft({TextLeft, detailTop, BodyWidth, boxHeight}, height));
    detailLine_->SetBounds({0, 0, DetailStripe, boxHeight});
    detailView_->SetBounds({DetailPaddingX, DetailPaddingY, DetailTextWidth, viewHeight});
    ui_kit::View(*detailView_).SetContentLength(detailHeight);
    detail_->SetBounds({0, viewHeight - detailHeight, DetailTextWidth, detailHeight});
    rule_->SetBounds(TopLeft({PaddingSide, ruleTop, Width - PaddingSide * 2, 1}, height));

    // Buttons keep their order: left ones from the left edge, the rest ending at the right edge.
    float left = PaddingSide, right = Width - PaddingSide;
    for (std::size_t i = content_.buttons.size(); i-- > 0;)
    {
        if (content_.buttons[i].left)
            continue;
        const float width = ButtonWidth(content_.buttons[i], laidOut_[2 + i]);
        right -= width;
        buttons_[i]->SetBounds(TopLeft({right, buttonTop, width, ButtonHeight}, height));
        right -= ButtonGap;
    }
    for (std::size_t i = 0; i < content_.buttons.size(); ++i)
    {
        if (!content_.buttons[i].left)
            continue;
        const float width = ButtonWidth(content_.buttons[i], laidOut_[2 + i]);
        buttons_[i]->SetBounds(TopLeft({left, buttonTop, width, ButtonHeight}, height));
        left += width + ButtonGap;
    }
}

void UiAlert::Choose(const std::size_t index) noexcept
{
    chosen_ = index;
    Hide();
}

void UiAlert::ProcessActions(const std::span<const Action> actions) noexcept
{
    for (const Action &action : actions)
    {
        if (chosen_ || !IsOpen())
            return;
        if (action.Type() != ActionType::Clicked)
            continue;
        const auto clicked = std::ranges::find_if(buttons_, [&action](const auto &button) {
            return button->Id() == action.source;
        });
        if (clicked != buttons_.end())
            Choose(static_cast<std::size_t>(clicked - buttons_.begin()));
    }
}

std::optional<std::size_t> UiAlert::Update(const InputState &input)
{
    if (chosen_)
        return std::exchange(chosen_, std::nullopt);
    if (!IsOpen())
        return {};
    // Measured text replaces the estimates once the renderer has laid it out.
    if (Measurements() != laidOut_)
        Layout();
    // The key that led to the alert must not also answer it.
    if (!keysReady_)
    {
        keysReady_ = true;
        return {};
    }
    const bool control = input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    if (control && input.WasKeyPressed('C'))
        CopyToClipboard(content_.detail.empty() ? content_.message : content_.detail);
    // The alert holds no field, and no field outside it keeps the focus while it is open: no key is a field's.
    if (const auto key = modal_.KeyChoice(input, KeyboardResult{}))
    {
        const auto button = std::ranges::find(buttons_, *key, [](const auto &node) { return node->Id(); });
        if (button != buttons_.end())
            Choose(static_cast<std::size_t>(button - buttons_.begin()));
    }
    return std::exchange(chosen_, std::nullopt);
}

std::optional<std::size_t> AnswerAlert(UiAlert &alert, Visual2DCanvas &canvas, Visual2DInputRouter &router,
                                       const Size windowPixels, const InputState &input)
{
    const auto point = input.IsMouseInsideWindow()
        ? MapScreenPointer({static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
                           windowPixels, canvas)
        : std::nullopt;
    PointerInput pointer{};
    pointer.available = point.has_value();
    pointer.position = point.value_or(Point{});
    pointer.leftButtonDown = input.IsMouseButtonDown(MouseButton::Left);
    pointer.leftButtonPressed = input.WasMouseButtonPressed(MouseButton::Left);
    pointer.leftButtonReleased = input.WasMouseButtonReleased(MouseButton::Left);
    pointer.wheelDelta = SceneWheelDelta(input);
    router.Process(canvas, pointer);
    alert.ProcessActions(canvas.TakeActions());
    const auto answer = alert.Update(input);
    if (!alert.IsOpen())
        router.Reset(canvas);
    return answer;
}

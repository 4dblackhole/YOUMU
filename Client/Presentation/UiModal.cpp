#include "Presentation/UiModal.h"
#include "Presentation/NodeParts.h"
#include "Presentation/SkinVisualComponent.h"
#include "App/AssetPaths.h"
#include "Presentation/UiFonts.h"
#include "Presentation/UiKit.h"
#include "Contract/ContractFailure.h"
#include <ranges>
#include <algorithm>
#include <cmath>

using namespace PhantomCore;
using namespace ui_modal;

namespace
{
    constexpr float TitleTop = 28, TitleHeight = 33, CloseSize = 32, ButtonPadding = 16, PrimaryPadding = 26;
    // The reset button's icon and text: room, icon, gap; the close button's icon stands this far in.
    constexpr float ResetRoom = 17, ResetIcon = 18, ResetGap = 8, CloseInset = 7;
    constexpr float BandHeight = 4, SparkleWidth = 22;
    constexpr Color Transparent{1, 1, 1, 0};
    constexpr auto Surface = ui_colors::Rgb(0xF0F8FF, .98F);
    constexpr auto FooterRule = ui_colors::Rgb(0xD3E2F8), Sparkle = ui_colors::Rgb(0x5B8FE6);
    constexpr auto PressedFill = ui_colors::Rgb(0xE6EEFC), Danger = ui_colors::theme::Danger;
    constexpr auto FieldFill = ui_colors::Rgb(0xFFFFFF, .74F), FieldDisabled = ui_colors::Rgb(0xFFFFFF, .4F);

    void Paint(Visual2DNode &node, const Color normal, const Color hovered, const Color pressed, const Color disabled)
    {
        VisualStyle style{};
        style.normal = normal;
        style.hovered = hovered;
        style.pressed = pressed;
        style.disabled = disabled;
        ui_node::Require<SpriteVisualComponent>(node).SetStyle(style);
    }
    void Paint(Visual2DNode &node, const Color color)
    {
        Paint(node, color, color, color, color);
    }
    void StyleText(const UiFonts &fonts, TextVisualComponent &text, const float size, const std::uint16_t weight,
                   const Color color, const TextAlignment alignment = TextAlignment::Leading)
    {
        text.SetFont(fonts.Text(text.Text()));
        text.SetFontSize(size);
        text.SetFontWeight(weight);
        text.SetTextColor(color);
        text.SetHorizontalAlignment(alignment);
    }
    Visual2DNode &Fill(Visual2DNode &parent, std::string name, const Color color)
    {
        auto &node = CreatePanel(parent, {}, std::move(name));
        Paint(node, color);
        return node;
    }
} // namespace

namespace ui_modal
{
    void Place(Visual2DNode &node, const Rect topLeftBounds, const float parentHeight)
    {
        node.SetBounds(TopLeft(topLeftBounds, parentHeight));
    }

    Visual2DNode &CreateText(const UiFonts &fonts, Visual2DNode &parent, std::string name, const float size,
                             const std::uint16_t weight, const Color color)
    {
        auto &label = CreateLabel(parent, {}, L"", std::move(name));
        StyleText(fonts, ui_node::Require<TextVisualComponent>(label), size, weight, color);
        return label;
    }

    void SetText(const UiFonts &fonts, Visual2DNode &node, const std::wstring_view text)
    {
        auto &component = ui_node::Require<TextVisualComponent>(node);
        component.SetFont(fonts.Text(text));
        component.SetText(std::wstring(text));
    }

    float EstimateWidth(const std::wstring_view text, const float size) noexcept
    {
        float width = 0;
        for (const wchar_t character : text)
            width += character >= 0x1100 ? size : size * (character == L' ' ? .3F : .55F);
        return width;
    }

    Visual2DNode &CreateField(const UiTheme &theme, Visual2DNode &parent, std::string name, const bool number)
    {
        auto &field = CreateButton(parent, {}, L"", std::move(name));
        static_cast<void>(Fill(field, "Line", FieldLine));
        static_cast<void>(ui_kit::FormField(theme, field, {}, number, "Input"));
        StyleField(field, true);
        return field;
    }

    TextFieldComponent &FieldInput(Visual2DNode &field)
    {
        for (const auto &child : field.Children())
            if (auto *input = child->GetComponent<TextFieldComponent>())
                return *input;
        FailContract("A field box made by CreateField has its text field.");
    }

    namespace
    {
        // Whether action comes from the text field in field's box.
        [[nodiscard]] bool FromField(const Visual2DNode &field, const Action &action)
        {
            return std::ranges::any_of(field.Children(), [&action](const auto &child) {
                return child->Id() == action.source && child->GetComponent<TextFieldComponent>() != nullptr;
            });
        }
        [[nodiscard]] std::optional<FieldRequest> RequestOf(const bool fromField, const Action &action)
        {
            if (!fromField)
                return std::nullopt;
            if (action.Type() == ActionType::TextSubmitted)
                return FieldRequest::Apply;
            return action.Type() == ActionType::TextCanceled ? FieldRequest::Close : FieldRequest::None;
        }
    } // namespace

    std::optional<FieldRequest> FieldRequestOf(const std::span<Visual2DNode *const> fields, const Action &action)
    {
        return RequestOf(std::ranges::any_of(fields, [&action](const Visual2DNode *field) {
                             return FromField(*field, action);
                         }),
                         action);
    }

    std::optional<FieldRequest> FieldRequestOf(const std::span<const Borrowed<Visual2DNode>> fields,
                                               const Action &action)
    {
        return RequestOf(std::ranges::any_of(fields, [&action](const Borrowed<Visual2DNode> &field) {
                             return FromField(*field, action);
                         }),
                         action);
    }

    bool ScreenKeyPressed(const InputState &input, const KeyboardResult &keys, const std::uint16_t virtualKey) noexcept
    {
        return input.WasKeyPressed(virtualKey) && !keys.Captures(virtualKey);
    }

    void FocusField(Visual2DKeyboardRouter &router, Visual2DCanvas &canvas, const NodeId field, ITextInputHost *const host)
    {
        if (!router.Focus(canvas, field, host))
            return;
        if (auto *node = canvas.FindNode(field))
            node->GetComponent<TextFieldComponent>()->SelectAll();
    }

    void SetFieldText(Visual2DNode &field, const std::wstring_view text)
    {
        FieldInput(field).SetText(text);
    }

    void PlaceField(Visual2DNode &field, const Rect topLeftBounds, const float parentHeight)
    {
        Place(field, topLeftBounds, parentHeight);
        field.SetClipRect({0, 0, topLeftBounds.width, topLeftBounds.height});
        for (const auto &child : field.Children())
        {
            if (child->Name() == "Line")
                child->SetBounds({0, 0, topLeftBounds.width, 2});
            else if (child->Name() == "Input")
                child->SetBounds({0, 0, topLeftBounds.width, topLeftBounds.height});
        }
    }

    void StyleField(Visual2DNode &field, const bool enabled)
    {
        const bool focused = FieldInput(field).HasKeyboardFocus();
        Paint(field, enabled ? FieldFill : FieldDisabled, enabled ? ui_colors::White : FieldDisabled,
              PressedFill, FieldDisabled);
        field.SetEnabled(enabled);
        for (const auto &child : field.Children())
        {
            if (child->Name() == "Line")
                Paint(*child, focused ? Brand : FieldLine);
            else if (child->Name() == "Input")
                child->SetEnabled(enabled);
        }
    }

    Visual2DNode &CreateRule(Visual2DNode &parent, std::string name)
    {
        return Fill(parent, std::move(name), Rule);
    }

    ImageLease LeaseIcon(ScreenVisual2DManager *visuals, const SkinSetSelection &skin, const wchar_t *key)
    {
        return visuals ? LeaseSkinImage(*visuals, skin, Common(skin, key)) : ImageLease{};
    }

    Visual2DNode &CreateIcon(Visual2DNode &parent, std::string name, const ImageHandle image, const Color tint)
    {
        auto &icon = CreateSprite(parent, {}, image, std::move(name));
        // A style would replace the sprite's image, so the icon is only tinted. Without an image the sprite
        // would draw a tinted square, so it stays transparent.
        if (image)
            ui_node::Require<SpriteVisualComponent>(icon).SetTint(tint);
        else
            Paint(icon, Transparent);
        return icon;
    }

} // namespace ui_modal

UiModal::UiModal(Visual2DCanvas &canvas, const SkinSetSelection &skin, const UiTheme &theme, Setup setup)
    : theme_(theme), fonts_(theme.Fonts()), canvas_(canvas), modal_(canvas, theme.Dialog(), setup.prefix),
      width_(setup.width)
{
    const auto &prefix = setup.prefix;
    // The engine frame's scrim takes every pointer, so nothing behind the modal reacts.
    overlay_ = modal_.Scrim();
    panel_ = modal_.Panel();
    Paint(*panel_, Surface);
    band_ = Fill(*panel_, "Band", Brand);
    sparkle_ = CreateText(*fonts_, *panel_, "Sparkle", 18, 900, Sparkle);
    SetText(*fonts_, *sparkle_, L"✦");
    title_ = CreateText(*fonts_, *panel_, prefix + ".Title", 26, 900, Ink);
    if (setup.close)
    {
        ButtonStyle closeLook = theme_->GhostButton();
        closeLook.padding = CloseInset;
        closeIcon_ = LeaseIcon(setup.visuals.Get(), skin, L"Icons.x");
        close_ = ui_kit::IconButton(closeLook, *panel_, {}, closeIcon_.Get(), L"", prefix + ".Close");
    }
    body_ = panel_->CreateChild(prefix + ".Body");
    status_ = panel_->CreateChild(prefix + ".Status");
    statusBar_ = Fill(*status_, "Bar", Danger);
    statusIconImage_ = LeaseIcon(setup.visuals.Get(), skin, L"Icons.alert");
    statusIcon_ = CreateIcon(*status_, "Icon", statusIconImage_.Get(), Danger);
    statusText_ = CreateText(*fonts_, *status_, prefix + ".StatusText", 13, 600, Danger);
    status_->SetVisible(false);
    rule_ = Fill(*panel_, "FooterRule", FooterRule);

    if (setup.reset)
    {
        ButtonStyle resetLook = theme_->GhostButton();
        resetLook.padding = ResetRoom;
        resetLook.iconSize = ResetIcon;
        resetLook.iconGap = ResetGap;
        resetIcon_ = LeaseIcon(setup.visuals.Get(), skin, L"Icons.retry");
        reset_ = ui_kit::IconButton(resetLook, *panel_, {}, resetIcon_.Get(), L"", prefix + ".Reset");
    }
    if (setup.cancel)
    {
        cancel_ = ui_kit::Button(theme_->SecondaryButton(), *panel_, {}, L"", prefix + ".Cancel");
        static_cast<void>(Fill(*cancel_, "Line", FieldLine));
    }
    // The primary action is the theme's cobalt parallelogram.
    primary_ = ui_kit::Button(theme_->PrimaryButton(), *panel_, {}, L"", prefix + ".Apply");
    themeRevision_ = theme_->Revision();
    const Visual2DNode *escape = cancel_ ? cancel_.Get() : close_.Get();
    modal_.SetKeyButtons(primary_->Id(), escape ? std::optional<NodeId>{escape->Id()} : std::nullopt);
}

std::optional<Action> UiModal::KeyClick(const InputState &input, const KeyboardResult &keys) const noexcept
{
    const auto chosen = modal_.KeyChoice(input, keys);
    if (!chosen)
        return std::nullopt;
    return Action{*chosen, Action::Clicked{}, 0};
}

void UiModal::SetTexts(const std::wstring_view title, const std::wstring_view reset, const std::wstring_view cancel,
                       const std::wstring_view primary)
{
    if (!panel_)
        return;
    SetText(*fonts_, *title_, title);
    if (reset_.Get())
        SetText(*fonts_, *reset_, reset);
    if (cancel_.Get())
        SetText(*fonts_, *cancel_, cancel);
    SetText(*fonts_, *primary_, primary);
}

void UiModal::SetStatus(const std::wstring_view text)
{
    if (!status_)
        return;
    statusVisible_ = !text.empty();
    SetText(*fonts_, *statusText_, text);
    status_->SetVisible(statusVisible_);
}

Visual2DNode &UiModal::Body() const
{
    return *body_;
}

void UiModal::Layout(const float bodyHeight)
{
    // A skin chosen since the modal was made gives the primary action its new shape.
    if (themeRevision_ != theme_->Revision())
    {
        themeRevision_ = theme_->Revision();
        if (auto *look = primary_->GetComponent<ButtonStyleComponent>())
            look->SetStyle(theme_->PrimaryButton());
    }
    bodyHeight_ = bodyHeight;
    const float statusSpace = statusVisible_ ? StatusGap + StatusHeight : 0.0F;
    const float height = BodyTop + bodyHeight + statusSpace + BodyBottomSpace;
    // The engine frame centres the panel and scales it where it does not fit.
    modal_.SetPanelSize({width_, height});
    scale_ = modal_.Scale();
    Place(*band_, {0, 0, width_, BandHeight}, height);
    Place(*sparkle_, {Padding, TitleTop + 2, SparkleWidth, 24}, height);
    Place(*title_, {Padding + SparkleWidth, TitleTop, width_ - Padding * 2 - SparkleWidth - CloseSize, TitleHeight},
          height);
    if (close_.Get())
        Place(*close_, {width_ - Padding - CloseSize, TitleTop, CloseSize, CloseSize}, height);
    Place(*body_, {Padding, BodyTop, BodyWidth(), bodyHeight}, height);
    const float statusTop = BodyTop + bodyHeight + StatusGap;
    Place(*status_, {Padding, statusTop, BodyWidth(), StatusHeight}, height);
    statusBar_->SetBounds({0, 0, 3, StatusHeight});
    statusIcon_->SetBounds({12, (StatusHeight - 18) / 2, 18, 18});
    statusText_->SetBounds({38, 0, BodyWidth() - 38, StatusHeight});
    LayoutFooter(height);
}

void UiModal::LayoutFooter(const float panelHeight)
{
    const float ruleTop = panelHeight - BodyBottomSpace + FooterGap;
    Place(*rule_, {Padding, ruleTop, BodyWidth(), 1}, panelHeight);
    const float top = ruleTop + 1 + FooterPadding;
    if (reset_.Get())
    {
        const float resetWidth = ResetRoom + ResetIcon + ResetGap +
                                 EstimateWidth(ui_node::Require<TextVisualComponent>(*reset_).Text(), 14) + ResetRoom;
        Place(*reset_, {Padding, top, resetWidth, ButtonHeight}, panelHeight);
    }
    float right = width_ - Padding;
    LayoutPrimary(right, top);
    right -= primary_->NodeSize().width + 8;
    if (cancel_.Get())
    {
        const float width = EstimateWidth(ui_node::Require<TextVisualComponent>(*cancel_).Text(), 14) + ButtonPadding * 2;
        Place(*cancel_, {right - width, top, width, ButtonHeight}, panelHeight);
        for (const auto &child : cancel_->Children())
            child->SetBounds({0, 0, width, 2});
    }
}

void UiModal::LayoutPrimary(const float right, const float top)
{
    const float panelHeight = panel_->NodeSize().height;
    const float width = EstimateWidth(ui_node::Require<TextVisualComponent>(*primary_).Text(), 14) + PrimaryPadding * 2;
    Place(*primary_, {right - width, top, width, ButtonHeight}, panelHeight);
}

void UiModal::SetVisible(const bool visible) noexcept
{
    if (visible)
        modal_.Open();
    else
        modal_.Close();
}

bool UiModal::Owns(const NodeId source) const noexcept
{
    if (!IsVisible())
        return false;
    for (const auto *node = canvas_->FindNode(source); node; node = node->Parent())
    {
        if (!node->IsVisible() || !node->IsEnabled())
            return false;
        if (node == panel_)
            return true;
    }
    return false;
}

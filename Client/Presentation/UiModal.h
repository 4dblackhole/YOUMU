#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiTheme.h"
#include <array>
#include <optional>
#include <span>
#include <cstdint>
#include <string>

// UI-02 flat modal (popups.css .modal) shared by Play options and the song and record filters. A navy scrim
// covers the canvas and takes every pointer; the centred light panel carries a 4px cobalt band, "✦ Title" at the
// top left, an optional ✕, the body, an optional error line, a rule and the footer: Reset at the left, Cancel
// and the primary action at the right. Body widgets are placed from the body's top-left in logical pixels.
// A screen the modal does not fit scales it down (the engine frame). Enter chooses the primary action and Esc the
// cancel button (or the ✕) while no focused field takes the key.
class UiModal final
{
  public:
    struct Setup
    {
        std::string prefix; // Node names: <prefix>.Overlay, .Panel, .Body, .Title, .Close, .Reset, .Cancel, .Apply.
        float width{560};
        bool close{true};
        bool cancel{true};
        PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals; // Icons are skipped without it (tests).
        bool reset{true};
    };
    static constexpr float Padding = 24, BodyTop = 81, StatusGap = 12, StatusHeight = 30;
    static constexpr float FooterGap = 16, FooterPadding = 16, ButtonHeight = 40, BottomPadding = 24;
    static constexpr float BodyBottomSpace = FooterGap + 1 + FooterPadding + ButtonHeight + BottomPadding;

    // canvas: the host's, which releases the modal before the Canvas. theme: the game client's (or a test's), which
    // outlives every view and so the modal it owns. skin is read only here (the icons).
    UiModal(PhantomCore::Visual2DCanvas &canvas, const SkinSetSelection &skin, const UiTheme &theme, Setup setup);
    UiModal(const UiModal &) = delete;
    UiModal &operator=(const UiModal &) = delete;

    void SetTexts(std::wstring_view title, std::wstring_view reset, std::wstring_view cancel, std::wstring_view primary);
    // A disabled primary action takes no click and no Enter.
    void SetPrimaryEnabled(bool enabled) { primary_->SetEnabled(enabled); }
    // An empty text hides the error line.
    void SetStatus(std::wstring_view text);
    // Sizes the panel for a body of this height, centres it on the canvas and scales it where it does not fit.
    void Layout(float bodyHeight);
    void SetVisible(bool visible) noexcept;
    [[nodiscard]] bool IsVisible() const noexcept { return modal_.IsOpen(); }
    [[nodiscard]] PhantomCore::Visual2DNode &Body() const;
    [[nodiscard]] float BodyWidth() const noexcept { return width_ - 2 * Padding; }
    [[nodiscard]] float BodyHeight() const noexcept { return bodyHeight_; }
    [[nodiscard]] float Scale() const noexcept { return scale_; }
    // True when the node lies inside the visible panel (actions from the scrim or hidden rows are ignored).
    [[nodiscard]] bool Owns(PhantomCore::NodeId source) const noexcept;
    [[nodiscard]] bool IsClose(PhantomCore::NodeId id) const noexcept { return close_ && close_->Id() == id; }
    [[nodiscard]] bool IsReset(PhantomCore::NodeId id) const noexcept { return reset_ && reset_->Id() == id; }
    [[nodiscard]] bool IsCancel(PhantomCore::NodeId id) const noexcept { return cancel_ && cancel_->Id() == id; }
    [[nodiscard]] bool IsPrimary(PhantomCore::NodeId id) const noexcept { return primary_ && primary_->Id() == id; }
    // The footer and ✕ clicks of a modal that edits a draft: runs `apply` for the primary action, `close` for ✕ or
    // Cancel and `reset` for Reset. False when `action` clicked none of them.
    template <class Apply, class Close, class Reset>
    [[nodiscard]] bool ProcessFooter(const PhantomCore::Action &action, const Apply &apply, const Close &close,
                                     const Reset &reset) const
    {
        if (action.Type() != PhantomCore::ActionType::Clicked)
            return false;
        if (IsPrimary(action.source))
            apply();
        else if (IsClose(action.source) || IsCancel(action.source))
            close();
        else if (IsReset(action.source))
            reset();
        else
            return false;
        return true;
    }
    // The click of the button Enter or Esc chose in this Update (PhantomCore::Modal::KeyChoice); the host handles it
    // like a pointer click.
    [[nodiscard]] std::optional<PhantomCore::Action> KeyClick(const PhantomCore::InputState &input,
                                                             const PhantomCore::KeyboardResult &keys) const noexcept;
    // Whether action says the overlay layer closed the modal on its own (an alert does not; a Scene leaving does).
    [[nodiscard]] bool WasDismissed(const PhantomCore::Action &action) const noexcept
    {
        return modal_.WasDismissed(action);
    }

  private:
    void LayoutFooter(float panelHeight);
    void LayoutPrimary(float right, float top);
    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::Borrowed<const UiFonts> fonts_;
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    // The close, status and reset icons' images; declared before modal_, whose nodes draw them.
    PhantomCore::ImageLease closeIcon_, statusIconImage_, resetIcon_;
    // The engine dialog frame: scrim and centred panel in the overlay layer.
    PhantomCore::Modal modal_;
    // Nodes of the frame (modal_), which owns them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> overlay_, panel_, band_, sparkle_, title_, close_, body_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> status_, statusBar_, statusIcon_, statusText_, rule_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> reset_, cancel_, primary_;
    const float width_;
    float bodyHeight_{}, scale_{1};
    bool statusVisible_{};
    // The theme revision the primary action's style came from.
    std::uint64_t themeRevision_{};
};

// Widgets of the flat modals (flat.css): white fields with a 2px underline. Switches and tabs are UiKit's.
namespace ui_modal
{
    inline constexpr auto Ink = ui_colors::theme::Ink, Caption = ui_colors::theme::Caption;
    inline constexpr auto BrandText = ui_colors::theme::BrandText, Brand = ui_colors::theme::Brand;
    inline constexpr auto FieldLine = ui_colors::theme::FieldLine, Rule = ui_colors::theme::Rule;

    // Visual2D places children from the parent's bottom-left; layouts here are written from the top-left.
    [[nodiscard]] constexpr PhantomCore::Rect TopLeft(const PhantomCore::Rect bounds, const float parentHeight) noexcept
    {
        return {bounds.x, parentHeight - bounds.y - bounds.height, bounds.width, bounds.height};
    }
    void Place(PhantomCore::Visual2DNode &node, PhantomCore::Rect topLeftBounds, float parentHeight);

    // Captions are English (Nunito); a localized string picks Noto Sans KR by itself. The helpers that set a face
    // take the fonts their caller borrowed from the game client.
    [[nodiscard]] PhantomCore::Visual2DNode &CreateText(const UiFonts &fonts, PhantomCore::Visual2DNode &parent,
                                                        std::string name, float size, std::uint16_t weight,
                                                        PhantomCore::Color color);
    void SetText(const UiFonts &fonts, PhantomCore::Visual2DNode &node, std::wstring_view text);
    // Rough caption width for button sizing (Nunito, Latin).
    [[nodiscard]] float EstimateWidth(std::wstring_view text, float size) noexcept;

    // A text box holding an engine text field ("Input", the box's whole area) the user types into. A number field
    // draws Barlow Semi Condensed (the game's number face) and takes only digits, '.' and '-'; a text field takes
    // Nunito or Noto Sans KR by its text (UiTheme::FormField). The Scene's keyboard router gives it the focus.
    [[nodiscard]] PhantomCore::Visual2DNode &CreateField(const UiTheme &theme, PhantomCore::Visual2DNode &parent,
                                                         std::string name, bool number);
    // The text field of a box made by CreateField.
    [[nodiscard]] PhantomCore::TextFieldComponent &FieldInput(PhantomCore::Visual2DNode &field);
    // What a field's text field asks of its modal: Enter applies the modal, Escape (outside a composition) closes it.
    enum class FieldRequest : std::uint8_t
    {
        None,
        Apply,
        Close,
    };
    // The request of an action from one of fields' text fields (None for its other reports); empty for an action of
    // another source.
    [[nodiscard]] std::optional<FieldRequest> FieldRequestOf(std::span<PhantomCore::Visual2DNode *const> fields,
                                                             const PhantomCore::Action &action);
    [[nodiscard]] std::optional<FieldRequest> FieldRequestOf(
        std::span<const PhantomCore::Borrowed<PhantomCore::Visual2DNode>> fields, const PhantomCore::Action &action);
    // A key pressed in this Update that no focused text field took (KeyboardResult::Captures: Escape, Enter and
    // characters are a field's, F1-F24 never). Every modal reads its own keys through this.
    [[nodiscard]] bool ScreenKeyPressed(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys,
                                        std::uint16_t virtualKey) noexcept;
    // Gives a dialog's text field (TakeFocusRequest) the keyboard with its text selected.
    void FocusField(PhantomCore::Visual2DKeyboardRouter &router, PhantomCore::Visual2DCanvas &canvas,
                    PhantomCore::NodeId field, PhantomCore::ITextInputHost *host);
    // Replaces a field's text (no action).
    void SetFieldText(PhantomCore::Visual2DNode &field, std::wstring_view text);
    void PlaceField(PhantomCore::Visual2DNode &field, PhantomCore::Rect topLeftBounds, float parentHeight);
    // Paints a field box for its state; the underline is cobalt while its text field has the keyboard focus.
    void StyleField(PhantomCore::Visual2DNode &field, bool enabled);

    [[nodiscard]] PhantomCore::Visual2DNode &CreateRule(PhantomCore::Visual2DNode &parent, std::string name);
    // A skin line icon's image; empty without visuals (tests) or when it does not load.
    [[nodiscard]] PhantomCore::ImageLease LeaseIcon(PhantomCore::ScreenVisual2DManager *visuals,
                                                    const SkinSetSelection &skin, const wchar_t *key);
    // A sprite of a line icon tinted to a caption colour; transparent without an image. The caller keeps the image's
    // lease while the sprite lives.
    [[nodiscard]] PhantomCore::Visual2DNode &CreateIcon(PhantomCore::Visual2DNode &parent, std::string name,
                                                        PhantomCore::ImageHandle image, PhantomCore::Color tint);

} // namespace ui_modal

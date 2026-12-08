#pragma once
#include "PhantomCore.h"
#include "Presentation/UiModal.h"
#include <functional>
#include <optional>
#include <string>

// A dialog that asks for one name (a collection folder's): the flat modal with a title, the name's caption and an
// engine text field, Cancel and OK. OK or Enter takes the name once the opener's check passes; a refused name shows
// why on the status line and the dialog stays. Cancel, the close button and Escape (outside an IME composition)
// close it without a name. Enter and Escape work wherever the focus is. A name longer than the field holds opens cut
// with tooLong on the status line, and the cut name is never taken as it is.
class UiNameDialog final
{
  public:
    // Why a name cannot be taken (shown on the status line), or nothing to take it; it may tidy the name it takes.
    // Borrowed for the open dialog: the opener keeps whatever the check reaches until the dialog closes.
    using NameCheck = std::function<std::optional<std::wstring>(std::wstring &name)>;
    struct Request
    {
        std::wstring title, caption, ok, cancel, name;
        NameCheck check;
        std::wstring tooLong; // Why a name longer than the field cannot be edited here.
    };
    // What an action of the dialog meant: handled when it answered a button or a key (not the field's focus or text
    // reports); the taken name after OK or Enter.
    struct Answer
    {
        bool handled{};
        std::optional<std::wstring> name;
    };

    // canvas, skin, theme: borrowed like UiModal's. prefix names the nodes (<prefix>.Overlay, .Field, .Apply...).
    UiNameDialog(PhantomCore::Visual2DCanvas &canvas, const SkinSetSelection &skin, const UiTheme &theme,
                 std::string prefix, PhantomCore::ScreenVisual2DManager *visuals);
    UiNameDialog(const UiNameDialog &) = delete;
    UiNameDialog &operator=(const UiNameDialog &) = delete;

    void Open(Request request);
    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept { return modal_.IsVisible(); }
    // Centres and scales the dialog for the Canvas's size now.
    void Layout();
    // The field to give the keyboard focus, once after Open.
    [[nodiscard]] std::optional<PhantomCore::NodeId> TakeFocusRequest() noexcept;
    [[nodiscard]] Answer ProcessAction(const PhantomCore::Action &action);
    // Enter and Escape that no focused field took: OK and Cancel.
    [[nodiscard]] Answer ProcessInput(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys);

  private:
    // OK or Enter: the name if the check takes it, else its reason on the status line.
    [[nodiscard]] Answer Submit();

    PhantomCore::Borrowed<const UiFonts> fonts_;
    UiModal modal_;
    // Nodes of the modal's body, which owns them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> caption_, field_;
    NameCheck check_;
    std::optional<PhantomCore::NodeId> focusRequest_;
    // The cut text of a name longer than the field, refused while the field still holds it, and why.
    std::optional<std::wstring> cut_;
    std::wstring tooLong_;
};

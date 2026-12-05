#pragma once
#include "PhantomCore.h"
#include "Presentation/UiModal.h"
#include <functional>
#include <optional>
#include <string>

// A dialog that asks for one name (a collection folder's): the flat modal with a title, the name's caption and an
// engine text field, Cancel and OK. OK or Enter takes the name once the opener's check passes; a refused name shows
// why on the status line and the dialog stays. Cancel, the close button and Escape (outside an IME composition)
// close it without a name.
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
    };
    // What an action of the dialog meant: handled when it was the dialog's; the taken name after OK or Enter.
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

  private:
    // OK or Enter: the name if the check takes it, else its reason on the status line.
    [[nodiscard]] Answer Submit();

    const UiFonts &fonts_;
    UiModal modal_;
    // Nodes of the modal's body, which owns them.
    PhantomCore::Visual2DNode *caption_{}, *field_{};
    NameCheck check_;
    std::optional<PhantomCore::NodeId> focusRequest_;
};

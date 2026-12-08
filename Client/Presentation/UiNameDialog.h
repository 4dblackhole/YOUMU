#pragma once
#include "PhantomCore.h"
#include "Presentation/UiModal.h"
#include <optional>
#include <string>

// A dialog that asks for one name (a collection folder's): the flat modal with a title, the name's caption and an
// engine text field, Cancel and OK. OK or Enter hands the name to the opener, which checks it and either Closes the
// dialog (the name is taken) or Refuses it (why shows on the status line and the dialog stays). Cancel, the close
// button and Escape (outside an IME composition) close it without a name. Enter and Escape work wherever the focus
// is. A name longer than the field holds opens cut with tooLong on the status line, and the cut name is never handed
// on as it is.
class UiNameDialog final
{
  public:
    struct Request
    {
        std::wstring title, caption, ok, cancel, name;
        std::wstring tooLong; // Why a name longer than the field cannot be edited here.
    };
    // What an action of the dialog meant: handled when it answered a button or a key (not the field's focus or text
    // reports); the name OK or Enter handed on, which the opener takes (Close) or refuses (Refuse).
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
    // The opener refuses the handed-on name: reason shows on the status line and the dialog stays open.
    void Refuse(const std::wstring &reason);
    [[nodiscard]] bool IsOpen() const noexcept { return modal_.IsVisible(); }
    // Centres and scales the dialog for the Canvas's size now.
    void Layout();
    // The field to give the keyboard focus, once after Open.
    [[nodiscard]] std::optional<PhantomCore::NodeId> TakeFocusRequest() noexcept;
    [[nodiscard]] Answer ProcessAction(const PhantomCore::Action &action);
    // Enter and Escape that no focused field took: OK and Cancel.
    [[nodiscard]] Answer ProcessInput(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys);

  private:
    // OK or Enter: the name for the opener, or the cut name refused with tooLong.
    [[nodiscard]] Answer Submit();

    PhantomCore::Borrowed<const UiFonts> fonts_;
    UiModal modal_;
    // Nodes of the modal's body, which owns them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> caption_, field_;
    std::optional<PhantomCore::NodeId> focusRequest_;
    // The cut text of a name longer than the field, refused while the field still holds it, and why.
    std::optional<std::wstring> cut_;
    std::wstring tooLong_;
};

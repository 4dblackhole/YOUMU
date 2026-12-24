#pragma once

#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiTheme.h"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Severity of an alert: the 4px top band and the icon take its colour.
enum class AlertKind
{
    Error,
    Warning,
    Info,
};

struct AlertButton
{
    std::wstring label;
    bool primary{}; // Cobalt slanted button at the right end, chosen by Enter.
    bool left{};    // Irreversible actions such as Discard sit apart at the left end.
    bool cancel{};  // Chosen by Esc.
};

// Title and button captions are English; the message is in the selected language and the detail is
// the raw diagnosis (path, error code) shown in a monospaced box. No buttons means a single OK.
struct AlertContent
{
    AlertKind kind{AlertKind::Error};
    std::wstring title, message, detail;
    std::vector<AlertButton> buttons;
};

// The shared alert dialog (UI-02 common part): a 480 wide panel in the engine dialog frame (Modal) over its host's
// Canvas, above every dialog opened before it; a press outside it does nothing and reaches nothing below. Its buttons
// are UiKit buttons and a long detail scrolls in an engine scroll view.
// The host routes pointer input to its Canvas as usual and, while IsOpen(), hands the Canvas's actions to
// ProcessActions and calls Update instead of handling its own input. Ctrl+C copies the detail (or the message)
// because engine text cannot be selected.
class UiAlert final
{
  public:
    static constexpr float Width = 480;

    // canvas: the host's, which releases the alert before the Canvas. skin, theme: the game client's, which outlive
    // every Scene and the alerts its views own. visuals may be null (tests); the icon is then left out.
    UiAlert(PhantomCore::Visual2DCanvas &canvas, const SkinSetSelection &skin, const UiTheme &theme,
            PhantomCore::ScreenVisual2DManager *visuals);
    UiAlert(const UiAlert &) = delete;
    UiAlert &operator=(const UiAlert &) = delete;
    void Show(AlertContent content);
    void Hide() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept;
    [[nodiscard]] const AlertContent &Content() const noexcept
    {
        return content_;
    }
    // The host Canvas's actions of this frame, taken while the alert is open: a button's click chooses it (Update
    // returns it); the other actions are dropped, since nothing under the alert takes input.
    void ProcessActions(std::span<const PhantomCore::Action> actions) noexcept;
    // Returns the chosen button and closes the alert: a click (ProcessActions), Enter for the primary button, Esc for
    // the cancel button (or the only one). Keys count from the frame after Show.
    [[nodiscard]] std::optional<std::size_t> Update(const PhantomCore::InputState &input);
    [[nodiscard]] PhantomCore::Visual2DNode *ButtonNode(std::size_t index) const noexcept;

  private:
    // Makes the buttons of the shown content, UiKit buttons whose clicks ProcessActions reads.
    void MakeButtons();
    [[nodiscard]] std::vector<float> Measurements() const;
    void Layout();
    [[nodiscard]] float TextHeight(PhantomCore::Visual2DNode &node, float estimate) const;
    [[nodiscard]] float TextWidth(PhantomCore::Visual2DNode &node, float estimate) const;
    void Choose(std::size_t index) noexcept;

    // The game client's; it outlives the alert (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiTheme> theme_;         // The same.
    PhantomCore::Borrowed<const UiFonts> fonts_;         // theme_'s.
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    // The icon's image (Show); declared before modal_, whose nodes draw it.
    PhantomCore::ImageLease iconImage_;
    // The engine dialog frame, which owns every node below.
    PhantomCore::Modal modal_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> panel_, band_, icon_, title_, message_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> detailBox_, detailLine_, detailView_, detail_, rule_;
    // Under panel_; MakeButtons ends these borrows before it removes the buttons for new ones.
    std::vector<PhantomCore::Borrowed<PhantomCore::Visual2DNode>> buttons_;
    AlertContent content_;
    std::optional<std::size_t> chosen_;
    // Heights and widths the last layout used, so measured text can correct it once.
    std::vector<float> laidOut_;
    bool keysReady_{};
};

// Gives an open alert that has `canvas` for itself this frame's input: the pointer through router, the clicks and the
// keys. The button it was answered with, once; the alert is closed then. windowPixels: the window's client size.
[[nodiscard]] std::optional<std::size_t> AnswerAlert(UiAlert &alert, PhantomCore::Visual2DCanvas &canvas,
                                                     PhantomCore::Visual2DInputRouter &router,
                                                     PhantomCore::Size windowPixels, const PhantomCore::InputState &input);

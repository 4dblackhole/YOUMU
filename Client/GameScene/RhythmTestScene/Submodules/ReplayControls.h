#pragma once
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include "ReplayControlValues.h"
#include "ReplayMarks.h"
#include "Texts/TextCatalog.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

// The replay's controls over the play screen: a strip along the bottom edge (Back, play or stop, -5s, +5s, the bar
// with its marks, the speed) and a plate at the top left that names what plays. It owns a Canvas under the pause menu,
// made on first Show. Display, pointer and keys only: it returns what the user asked for and the scene performs it.
//
// Keys: Space plays or stops, Left and Right jump 5 seconds, Esc goes back. Dragging the bar moves only its knob and
// the shown time; the release asks for one seek. The drag ends without one when another window comes to the front, and
// Esc during it only goes back.
class ReplayControls final
{
  public:
    static constexpr std::uint32_t CanvasOrder = 7; // Below SKIP (8), which a replay does not show.

    // theme, texts: the game client's, which outlive every Scene and the controls they own.
    ReplayControls(PhantomCore::ScreenVisual2DManager &visuals, const UiTheme &theme, const TextCatalog &texts)
        : visuals_(visuals), theme_(theme), texts_(texts)
    {
    }
    ~ReplayControls()
    {
        Shutdown();
    }
    ReplayControls(const ReplayControls &) = delete;
    ReplayControls &operator=(const ReplayControls &) = delete;

    // controls: the original play's pauses and clock moves (AttemptLog::Controls), copied for the bar's marks.
    void Show(std::span<const PlayControlEvent> controls, std::uint32_t width, std::uint32_t height);
    [[nodiscard]] bool Visible() const noexcept { return visible_; }
    // Shows state and returns this frame's commands; none while hidden.
    [[nodiscard]] ReplayCommands Update(const PhantomCore::InputState &input, const ReplayControlsState &state,
                                        double deltaSeconds);
    void Hide() noexcept;
    void OnResize(std::uint32_t width, std::uint32_t height);
    void Shutdown() noexcept;

  private:
    void CreateCanvas();
    // The strip and the plate in the theme's looks and the current language, instead of the old ones.
    void Build();
    void BuildStrip(PhantomCore::Visual2DNode &strip);
    void ForgetNodes() noexcept;
    // Places the strip's parts for the Canvas's width and the length label's text.
    void PlaceStrip();
    void ShowState(const ReplayControlsState &state);
    void ShowSpeed(double speed);
    void ShowSpan(const ReplaySpan &span);
    void ShowTag(std::wstring_view tag);
    void ShowBar(const ReplayControlsState &state);
    // The time under the knob while it is dragged, the state's otherwise.
    void ShowTime(const ReplayControlsState &state);
    void ProcessPointer(const PhantomCore::InputState &input, double deltaSeconds);
    // Puts the knob back; no command comes from the drag.
    void EndDrag() noexcept;
    [[nodiscard]] bool Dragging() const;
    [[nodiscard]] std::optional<PhantomCore::Point> Pointer(const PhantomCore::InputState &input) const;
    void TakeActions(const ReplayControlsState &state, ReplayCommands &commands);
    void TakeClick(PhantomCore::NodeId source, const ReplayControlsState &state, ReplayCommands &commands) const;
    void TakeKeys(const PhantomCore::InputState &input, const ReplayControlsState &state, ReplayCommands &commands) const;

    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    std::vector<PlayControlEvent> controls_;
    PhantomCore::ScreenCanvasHandle handle_;
    PhantomCore::Visual2DInputRouter router_;
    // handle_'s Canvas owns these; ForgetNodes lets them go before it does.
    struct Nodes
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> strip, rule, back, play, jumpBack, jumpAhead;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> time, bar, length, rateFrame, slower, rate, faster;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> tag, tagText;
    };
    std::optional<Nodes> nodes_; // Empty until Build, and while there is no Canvas.
    ReplayMarks marks_;
    std::optional<PhantomCore::Tooltip> hints_; // The marks' hints, on handle_'s Canvas.
    std::uint32_t width_{}, height_{};
    std::uint64_t textRevision_{}, themeRevision_{};
    // What the nodes show; empty right after Build, so the next state shows whole.
    struct Shown
    {
        std::optional<bool> playing;
        std::optional<double> speed;
        std::optional<ReplaySpan> span;
        std::optional<std::int64_t> seconds;
    };
    Shown shown_;
    bool visible_{};
    bool createFailed_{}; // The Canvas could not be created; Shutdown lets the next Show try again.
};

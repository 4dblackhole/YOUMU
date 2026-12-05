#pragma once
#include "EditorAction.h"
#include "EditorForm.h"
#include "EditorMenuBar.h"
#include "EditorRevisions.h"
#include "EditorWorkspace.h"
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include "Texts/TextCatalog.h"
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

// What the shell's buttons run. The view makes them: they reach its own steps (leaving, saving, the rate's Shift)
// through the context's view, like every EditorAction, so the shell knows no view.
struct EditorShellCommands
{
    EditorAction back, save, playPause, slower, faster, resetRate;
};

// The editor's frame around the tabs: the menu bar, the tab bar with the status line, and the footer (Back, play,
// the time field, the playback rate, the timeline, the length, Save). Engine controls on nodes of the editor's
// Canvas; each part changes its nodes only when its own numbers (EditorRevisions), the texts or the frame changed.
class EditorShell final
{
  public:
    // A part of the shell and the numbers it shows.
    enum class Part : std::uint8_t
    {
        Menu,      // Document names, unsaved dot, New badge: Document, Layout.
        Tabs,      // The tab bar and which tabs Create locks: Layout.
        Status,    // The status line: Status, Layout (it stands after the tabs).
        Captions,  // Back and Save (Save * with changes, Create for a new difficulty): Layout, Document.
        Transport, // Play or pause, the rate, whether the time field takes typing: Transport.
        Time,      // The time field and the timeline's thumb: Time, Transport, Document, Timeline (the range moved).
        Range,     // The timeline's range and the length: Document, Timeline.
        Count,
    };

    // theme: the game client's (through the editor view) or a test's; it outlives the shell.
    explicit EditorShell(const UiTheme &theme) noexcept;
    EditorShell(const EditorShell &) = delete;
    EditorShell &operator=(const EditorShell &) = delete;

    // canvas and frame (the editor's centred node of it) and texts outlive the shell until Shutdown. tabKeys: the
    // tabs' caption keys in tab bar order.
    void Initialize(PhantomCore::Visual2DCanvas &canvas, PhantomCore::Visual2DNode &frame, TextCatalog &texts,
                    std::array<std::string_view, EditorTabCount> tabKeys, EditorShellCommands commands);
    // Removes the shell's nodes; the view resets the Canvas after it.
    void Shutdown() noexcept;
    // The frame's width and scale (editor_layout::Frame).
    void Resize(float frameWidth, float scale);
    // Shows the workspace: each part only when its numbers moved, every part when the theme changed (a skin change).
    void Refresh(const EditorWorkspace &state);
    // Under a dialog drawn on the editor's surface (Curves, Find) the bars are dimmed and take no press, and the time
    // field no typing.
    void SetCovered(bool covered);
    // How many times a part changed its nodes (a test sees that unrelated changes leave it alone).
    [[nodiscard]] std::size_t Redraws(Part part) const noexcept;

    // An action of the shell's nodes: a menu's choice (named for the editor to run), a tab, the timeline, a footer
    // button, the time field's Enter or Escape.
    struct Answer
    {
        bool handled{};
        std::optional<EditorMenuAction> menu;
        std::optional<std::string> refused;
    };
    [[nodiscard]] Answer Handle(const PhantomCore::Action &action, const EditorActionContext &context);
    // Commits the time field when the focus left it; why a commit refused.
    [[nodiscard]] std::optional<std::string> Update(const EditorActionContext &context);
    [[nodiscard]] bool Editing() const;
    [[nodiscard]] EditorMenuBar &Menus() noexcept { return menus_; }
    // Whether node is one of the shell's (its controls take the pointer from the editor below them).
    [[nodiscard]] bool Contains(const PhantomCore::Visual2DNode &node) const noexcept;
    // The footer's controls, for tests that press them.
    struct Controls
    {
        EditorForm::Id back, save, play, slower, rate, faster, time;
    };
    [[nodiscard]] const Controls &FooterControls() const noexcept { return controls_; }
    [[nodiscard]] EditorForm &Footer() noexcept { return *footer_; }
    [[nodiscard]] PhantomCore::Visual2DNode *Timeline() const noexcept { return timeline_; }
    [[nodiscard]] PhantomCore::Visual2DNode *Tabs() const noexcept { return tabs_; }
    [[nodiscard]] PhantomCore::Visual2DNode *StatusLine() const noexcept { return status_; }

  private:
    [[nodiscard]] bool Moved(Part part, const EditorWorkspace &state);
    void ShowMenu(const EditorWorkspace &state);
    void ShowTabs(const EditorWorkspace &state);
    void ShowStatus(const EditorWorkspace &state);
    void ShowCaptions(const EditorWorkspace &state);
    void ShowTransport(const EditorWorkspace &state);
    void ShowTime(const EditorWorkspace &state);
    void ShowRange(const EditorWorkspace &state);
    void PlaceBars();
    // The theme's looks into the shell's nodes; every part shows again.
    void Restyle();

    const UiTheme &theme_;
    EditorMenuBar menus_;
    // Between Initialize and Shutdown: the game's texts, which outlive every scene.
    TextCatalog *texts_{};
    std::array<std::string_view, EditorTabCount> tabKeys_{};
    // Nodes under the frame node, owned by the Canvas; Shutdown removes them.
    PhantomCore::Visual2DNode *frame_{}, *tabBar_{}, *tabRule_{}, *tabs_{}, *status_{}, *tabCover_{};
    // The footer's own nodes (Canvas-owned, removed with the footer).
    PhantomCore::Visual2DNode *footerNode_{}, *footerRule_{}, *timeBox_{}, *timeLine_{}, *rateFrame_{};
    PhantomCore::Visual2DNode *timeline_{}, *length_{}, *footerCover_{}; // Canvas-owned, under footerNode_.
    // The footer's buttons and field under footerNode_, from Initialize until Shutdown.
    std::optional<EditorForm> footer_;
    Controls controls_{};
    float width_{1280}, scale_{1}, tabsRight_{};
    std::uint64_t themeRevision_{};
    bool covered_{};
    std::pair<double, double> range_{0, 1};
    std::array<EditorRevisionWatch, static_cast<std::size_t>(Part::Count)> watches_;
    std::array<std::size_t, static_cast<std::size_t>(Part::Count)> redraws_{};
};

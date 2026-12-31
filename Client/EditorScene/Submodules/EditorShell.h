#pragma once
#include "EditorAction.h"
#include "EditorForm.h"
#include "EditorLayout.h"
#include "EditorMenuBar.h"
#include "EditorRevisions.h"
#include "EditorSavedBand.h"
#include "EditorTransport.h"
#include "EditorWorkspace.h"
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include "Texts/TextCatalog.h"
#include <array>
#include <optional>
#include <string>
#include <string_view>

// What the shell's buttons run. The view makes them: they reach its own steps (leaving, saving, the rate's Shift)
// through the context's view, like every EditorAction, so the shell knows no view.
struct EditorShellCommands
{
    EditorAction back, save;
    EditorTransportCommands transport;
};

// The editor's frame around the tabs: the menu bar with the tabs, the transport row (EditorTransport), the footer
// (Back, the status line, Save) and the band that says a save succeeded (EditorSavedBand). Engine controls on nodes of the editor's Canvas; each part changes its nodes only
// when its own numbers (EditorRevisions), the texts or the frame changed.
class EditorShell final
{
  public:
    // A part of the shell and the numbers it shows.
    enum class Part : std::uint8_t
    {
        Menu,     // Document names, unsaved dot, New badge: Document, Layout.
        Tabs,     // The tabs and which of them Create locks: Layout.
        Status,   // The status line: Status.
        Captions, // Back and Save (Save * with changes, Create for a new difficulty): Layout, Document.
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
    void Refresh(EditorWorkspace &state);
    // How many times a part changed its nodes (a test sees that unrelated changes leave it alone).
    [[nodiscard]] std::size_t Redraws(const Part part) const noexcept { return watches_.Redraws(part); }

    // An action of the shell's nodes: a menu's choice (named for the editor to run), a tab, a control of the transport,
    // a footer button.
    struct Answer
    {
        bool handled{};
        std::optional<EditorMenuAction> menu;
        std::optional<EditorMessage> refused;
    };
    [[nodiscard]] Answer Handle(const PhantomCore::Action &action, const EditorActionContext &context);
    // Commits the time field when the focus left it; why a commit refused.
    [[nodiscard]] std::optional<EditorMessage> Update(const EditorActionContext &context);
    [[nodiscard]] bool Editing() const;
    [[nodiscard]] EditorMenuBar &Menus() noexcept { return menus_; }
    // Whether node is one of the shell's (its controls take the pointer from the editor below them).
    [[nodiscard]] bool Contains(const PhantomCore::Visual2DNode &node) const noexcept;
    // The transport row and the footer's buttons, for tests that read and press them.
    [[nodiscard]] const EditorTransport &Transport() const noexcept { return transport_; }
    struct Controls
    {
        EditorForm::Id back, save;
    };
    [[nodiscard]] const Controls &FooterControls() const noexcept { return controls_; }
    [[nodiscard]] EditorForm &Footer() noexcept { return *footer_; }
    [[nodiscard]] PhantomCore::Visual2DNode *Tabs() const noexcept { return menus_.Tabs(); }
    [[nodiscard]] PhantomCore::Visual2DNode *StatusLine() const noexcept { return status_.Get(); }

  private:
    void ShowMenu(const EditorWorkspace &state);
    void ShowTabs(const EditorWorkspace &state);
    void ShowStatus(const EditorWorkspace &state);
    void ShowCaptions(const EditorWorkspace &state);
    void PlaceFooter();
    // Shows the band when the workspace has saved since the last look.
    void ShowSaved(const EditorWorkspace &state);
    // The theme's looks into the shell's nodes; every part shows again.
    void Restyle();

    PhantomCore::Borrowed<const UiTheme> theme_;
    EditorMenuBar menus_;
    EditorTransport transport_;
    // Between Initialize and Shutdown: the game's texts, which outlive every scene.
    PhantomCore::Borrowed<TextCatalog> texts_;
    std::array<std::string_view, EditorTabCount> tabKeys_{}; // style-allow(reference-member): static table
    // Nodes under the frame node, owned by the Canvas; Shutdown removes them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> frame_, footerNode_, status_;
    // The footer's buttons under footerNode_, from Initialize until Shutdown.
    std::optional<EditorForm> footer_;
    Controls controls_{};
    // On a node under the frame node like the ones above.
    PhantomCore::Borrowed<EditorSavedBand> saved_;
    // The workspace's saves when the band was last shown.
    std::uint64_t shownSaves_{};
    float width_{editor_layout::BaseWidth};
    std::uint64_t themeRevision_{};
    EditorPartWatches<Part> watches_;
};

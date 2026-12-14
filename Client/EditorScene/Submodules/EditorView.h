#pragma once
#include "EditorFindReplace.h"
#include "Presentation/LiveWindow.h"
#include "EditorLayout.h"
#include "EditorShell.h"
#include "EditorStage.h"
#include "EditorSupport.h"
#include "EditorTextCache.h"
#include "EditorTextFields.h"
#include "EditorVisual.h"
#include "EditorWorkspace.h"
#include "Presentation/UiAlert.h"
#include "Presentation/UiListDialog.h"
#include "Tabs/IEditorTab.h"
#include "Texts/EditorScene/EditorTexts.h"
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// Text placement for the editor's own captions. Rectangles are frame
// coordinates; the text is centred vertically in its rectangle.
struct EditorTextStyle
{
    float size{14};
    PhantomCore::Color color{editor_ui::Ink};
    PhantomCore::TextAlignment alignment{PhantomCore::TextAlignment::Leading};
    std::uint16_t weight{700};
    bool number{};
};

// The editor's screen: the shell (EditorShell: menu bar, tab bar, footer), the modals (alert, Curves, Find/Replace)
// and the order of one frame. The page under the tab bar belongs to the current IEditorTab.
class EditorView final : public IEditorModeCanvas
{
  public:
    // The layers above the surface (1): fields, the shell's bars (3, EditorShell), the dialog scrim, the dialog's
    // surface and its fields while it is open.
    static constexpr std::int32_t FieldsZ = 2, DialogScrimZ = 4, DialogSurfaceZ = 5, DialogFieldsZ = 6;
    // skin, theme: the game client's, which outlive every Scene and the views they own.
    EditorView(PhantomCore::ScreenVisual2DManager &manager, EditorWorkspace &state, TextCatalog &texts,
               const SkinSetSelection &skin, const UiTheme &theme);
    ~EditorView() override;
    EditorView(const EditorView &) = delete;
    EditorView &operator=(const EditorView &) = delete;
    void Initialize(const PhantomCore::EngineServices &services);
    // The window changed size: lays the editor out for its Canvas again.
    void Resize()
    {
        if (node)
            ReloadSize();
    }
    void Shutdown() noexcept;
    void Build();
    void ReloadSize();
    bool Update(const PhantomCore::UpdateContext &context);

    // Frame and drawing primitives shared with the tabs (frame coordinates).
    [[nodiscard]] PhantomCore::Rect ToNode(PhantomCore::Rect) const noexcept;
    [[nodiscard]] const editor_layout::Frame &FrameLayout() const noexcept { return frame_; }
    [[nodiscard]] float ContentRight() const noexcept;
    // Body of the right panel under its header.
    [[nodiscard]] PhantomCore::Rect PanelBody() const noexcept;
    void PlaceNode(PhantomCore::Visual2DNode &, PhantomCore::Rect) const;
    void Label(PhantomCore::Rect, std::wstring, EditorTextStyle = {});
    // The content Label draws for the text and style, for a packet the caller adds to its own visual in this build.
    [[nodiscard]] PhantomCore::TextContentHandle SharedText(std::wstring_view text, const EditorTextStyle &style);
    void Icon(PhantomCore::Rect, std::wstring_view name, PhantomCore::Color);
    // Controls run their action after the build, with this view's context (EditorActionContext).
    void Control(PhantomCore::Rect, EditorAction action);
    void Button(PhantomCore::Rect r, std::wstring text, EditorAction action, bool selected = false);
    void FlatButton(PhantomCore::Rect, std::wstring, EditorAction, bool primary = false);
    // A labelled inline field over `r`; without a window it falls back to the popup editor.
    // Under an open modal layer the value is drawn only, since native editors would sit above it.
    void InputField(PhantomCore::Rect r, std::wstring label, std::wstring text, EditorTextFields::Commit commit,
                    bool number = false, bool showLabel = true, EditorTextFields::Typing typing = {});
    void DrawSwitch(PhantomCore::Rect row, std::wstring caption, bool on, EditorAction toggle);
    [[nodiscard]] EditorTextSet Texts() const noexcept;
    // The beat division slider sits over the rectangle a tab drew for it in this build; hidden otherwise.
    void PlaceDivisionSlider(PhantomCore::Rect rect) noexcept { divisionRect_ = rect; }
    // Curves dialog (YME [Interpolation]), opened from the Compose effect panel.
    void OpenCurves();
    // The pointer of the click being dispatched, for controls that read a position.
    [[nodiscard]] const std::optional<PhantomCore::Point> &LastPointer() const noexcept { return lastPointer_; }
    // Ctrl and Shift of the last pointer update: list rows add to or extend the selection.
    [[nodiscard]] bool ToggleSelection() const noexcept { return toggleSelection_; }
    [[nodiscard]] bool RangeSelection() const noexcept { return rangeSelection_; }
    // True while the last build failed and only the error, tab bar and footer are shown.
    [[nodiscard]] bool BuildFailed() const noexcept { return buildFailed_; }

    // IEditorModeCanvas
    EditorModeAreas Areas() const noexcept override;
    [[nodiscard]] const SkinSetSelection &Skin() const noexcept override { return *skin_; }
    // The fonts this view was lent; the tabs draw their own text packets with them.
    [[nodiscard]] const UiFonts &Fonts() const noexcept { return theme_->Fonts(); }
    // The theme this view was lent; a tab makes its engine controls with it.
    [[nodiscard]] const UiTheme &Theme() const noexcept { return *theme_; }
    // The skin's common icon name (Icons.<name>) as an image a control draws (leased once per path, see iconImages_);
    // empty when the skin has no such image.
    [[nodiscard]] PhantomCore::ImageHandle IconImage(std::wstring_view name);
    // The Canvas's overlay layer (a tab's popup menu).
    [[nodiscard]] PhantomCore::Visual2DOverlayLayer &Overlays();
    void Image(PhantomCore::Rect, const std::filesystem::path &, PhantomCore::Color) override;
    void ContainedImage(PhantomCore::Rect r, const std::filesystem::path &image, PhantomCore::Color tint) override;
    void ContainedThumbnail(PhantomCore::Rect r, const std::filesystem::path &image, PhantomCore::Color tint) override;
    float PixelScale() const noexcept override;
    void Box(PhantomCore::Rect r, PhantomCore::Color color, float radius = 0) override;
    void Text(PhantomCore::Rect r, std::wstring text, float size = 20,
              PhantomCore::Color color = editor_ui::Ink) override;
    // A mode's callbacks capture the mode and its context, which the view does not own (IEditorModeCanvas).
    void Button(PhantomCore::Rect r, std::wstring text, std::function<void()> action, bool selected = false) override;
    void Region(PhantomCore::Rect r, std::function<void()> action) override;
    void TextField(PhantomCore::Rect r, std::wstring label, std::wstring text, FieldCommit commit,
                   bool number) override;

  private:
    [[nodiscard]] EditorActionContext ActionContext() noexcept { return {*this, *state_, *texts_}; }
    // The button's face; the caller registers its control.
    void DrawButton(PhantomCore::Rect r, std::wstring text, bool selected);
    [[nodiscard]] IEditorTab &CurrentTab() const noexcept;
    void DrawImage(PhantomCore::Rect r, PhantomCore::ImageHandle image, PhantomCore::Color tint);
    // The chart background, kept to its ratio inside r (ContainedImage, ContainedThumbnail).
    void DrawContained(PhantomCore::Rect r, PhantomCore::ImageHandle image, PhantomCore::Color tint);
    // The image of path read for fit, leased for the build being drawn (see buildImages_).
    [[nodiscard]] PhantomCore::ImageHandle LeaseForBuild(const std::filesystem::path &path, PhantomCore::ImageFit fit);
    // A skin image (LeaseSkinImage) leased for the build being drawn; empty when neither it nor the Default Skin's
    // decodes, and then not tried again while the shown build lacks it.
    [[nodiscard]] PhantomCore::ImageHandle LeaseSkinForBuild(const std::filesystem::path &path);
    [[nodiscard]] std::optional<PhantomCore::Point> DesignPoint(const PhantomCore::InputState &) const;
    void DrawLetterbox();

    // One build: BeginBuild drops the last build's packets, controls and field declarations; SyncInputControls shows
    // the tabs' inputs and the division slider; EndBuild draws the letterbox and publishes the build. A failed build
    // runs the same three around its error line. The shell is no part of a build: it shows its own numbers.
    void BeginBuild();
    void EndBuild();
    void FindChartFiles();
    void BuildContent();
    void SyncInputControls();
    void SyncDivisionSlider();
    // What the shell's buttons run (EditorShellCommands).
    [[nodiscard]] EditorShellCommands ShellCommands();

    void CloseCurves();
    void ApplyCurves();
    // Returns why the name is refused, or nothing once the selected curve has it.
    [[nodiscard]] std::optional<std::string> RenameCurve(const std::string &name);
    void DrawCurvesDialog();
    // The curve the dialog edits: a built-in (read-only, its index) or the YME's own, and its expression.
    struct CurveChoice
    {
        std::optional<std::size_t> builtIn;
        std::string expression;
        // An own curve that exists in the draft table.
        bool editable{};
    };
    void DrawCurveList(PhantomCore::Rect dialog, float listTop);
    // Name and expression fields, the check line and the insertion chips; returns where the preview starts.
    [[nodiscard]] float DrawCurveEditor(PhantomCore::Rect area, const CurveChoice &);
    void DrawCurvePreview(PhantomCore::Rect plot, const CurveChoice &);
    void DrawCurveActions(PhantomCore::Rect dialog, const CurveChoice &);
    // Find/Replace dialog: two pattern lanes, matches in the range selected when it opened.
    void OpenFind();
    void CloseFind();
    void DrawFindDialog();
    void DrawPatternLane(int index, PhantomCore::Rect lane, std::wstring caption);
    // Handles the dialog's lane clicks and edge drags; true when the pointer belonged to a lane.
    bool UpdateFindPointer(const PhantomCore::InputState &, PhantomCore::Point);
    void RefreshFindMatches();
    void ShowFindMatch(std::size_t index);
    void ReplaceFindMatches(bool all);

    // Input: both routers take this Update's pointer and keys; then the controls' actions run.
    // wheel is the open window's; the editor reads it itself otherwise. Returns what a focused field took of the keys.
    PhantomCore::KeyboardResult RouteInput(const PhantomCore::InputState &input, float wheel);
    void ProcessActions();
    void ChangeDivision(const PhantomCore::Action &action);
    // Alt+F, F10 and Alt+E open a menu; a Ctrl shortcut closes an open menu and runs its action. typing: a field has
    // the keyboard (only Ctrl+S of the Ctrl shortcuts is the editor's then).
    void UpdateMenuKeys(const PhantomCore::InputState &input, bool typing);
    void ExecuteMenuAction(EditorMenuAction action);
    // Ends typing in every field (the view's and the shell's): the composition and the typed text commit.
    void EndEditing();
    // The shell's and the tabs' forms: a field the focus left commits.
    void UpdateForms();
    // What Box, Label, Text and Image draw into: the surface, or the dialog's own above the scrim while a dialog draws.
    [[nodiscard]] EditorVisual &Surface() noexcept;
    // The scrim shows while Curves or Find is open, over the whole Canvas; the dialog's fields rise above it.
    void SyncDialogScrim();
    // Whether a field of the view, the shell or a tab has the keyboard.
    [[nodiscard]] bool Typing() const;
    // Curves or Find is open (drawn on its own layer above the scrim, which covers the shell and the tabs' fields).
    [[nodiscard]] bool DialogOpen() const noexcept;
    // Whether the pointer rests on an engine control (the shell's, the current tab's), which takes the press from the
    // editor's drawn areas below it.
    [[nodiscard]] bool PointerOnShell() const;
    // A popup menu (the menu bar's, a tab's) holds the keyboard: this Update's keys and presses are its own.
    [[nodiscard]] bool PopupOpen() const;
    // Closes every open popup menu (a shortcut or a right press while one is open).
    void ClosePopups();
    void OpenDocumentFolder(const std::filesystem::path &path);
    void UpdateTimelineNavigation(const PhantomCore::InputState &, bool keyboardAllowed, bool pointerAllowed);
    bool UpdateKeyboard(const PhantomCore::InputState &);
    void UpdatePointer(const PhantomCore::UpdateContext &);
    void StepPlaybackRate(int direction, bool coarse);
    // Save, or Create for a new difficulty. A failure opens the alert (a rejected name or an existing
    // folder goes to the status line); returns whether the document was written.
    bool SaveDocument();
    void Paste(bool includeBlanks);
    // What stopped a paste or a pattern replacement, for the alert or the status line.
    [[nodiscard]] std::string RefusalText(const EditorWorkspace::BlockRefusal &refused) const;
    // Shared alert (UI-02): unsaved changes on leaving, save and paste failures. While it is open it
    // takes the pointer and keys; returns true when the editor should leave.
    enum class AlertPurpose
    {
        Notice,
        Leave
    };
    void ShowAlert(AlertContent content, AlertPurpose purpose);
    void ShowFailure(AlertKind kind, std::string_view titleKey, std::string_view messageKey, std::string detail);
    void ConfirmLeave();
    bool UpdateAlert(const PhantomCore::InputState &input);
    // The list window (EditorListWindow.cpp), opened by a mode's request (IEditorContext::EditList). While it is open
    // it takes the pointer and keys like the alert.
    void OpenList(EditorListRequest request);
    void UpdateList(const PhantomCore::InputState &input);
    void TakeListAnswer(UiListDialog::Answer answer);

    // The game owns the screen manager and the texts, which outlive every scene.
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals;
    // EditorScene declares its workspace before this view, so the workspace is destroyed after it.
    PhantomCore::Borrowed<EditorWorkspace> state_;
    PhantomCore::Borrowed<TextCatalog> texts_;
    // The game client's; it outlives the view (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiTheme> theme_;         // The same.
    // One page per EditorTab, in tab bar order.
    std::array<std::unique_ptr<IEditorTab>, EditorTabCount> tabs_;
    std::uint64_t textRevision_{};
    // A file image a build drew (the chart BG of Preview and of the Metadata thumbnail, the skin images of the score
    // and tools; an empty lease for a skin image that did not load) and its lease. The packets of the shown build keep
    // drawing it until the next build ends, so the images of a build are leased until then: drawnImages_ for the shown
    // build, buildImages_ for the one being drawn. Declared before `canvas`, so the Canvas goes first; Shutdown ends
    // them after resetting it.
    struct BuildImage
    {
        std::filesystem::path path;
        std::uint32_t step{};
        PhantomCore::ImageLease image;
    };
    std::vector<BuildImage> drawnImages_;
    std::vector<BuildImage> buildImages_;
    // The icons controls keep in their styles (IconImage), by path; they last as long as the view's Canvas. Declared
    // before `canvas` like the build images; Shutdown ends them after resetting it.
    std::map<std::filesystem::path, PhantomCore::ImageLease> iconImages_;
    // The image a build leased for path at a fit step; none when that build did not ask for it.
    [[nodiscard]] static const BuildImage *FindBuilt(const std::vector<BuildImage> &images,
                                                     const std::filesystem::path &path, std::uint32_t step);
    // Declared after tabs_: the canvas, whose nodes call back into the tabs, is destroyed first.
    PhantomCore::ScreenCanvasHandle canvas;
    // The nodes and the visual below are owned by `canvas`; Shutdown clears them together with resetting it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> node;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> divisionSliderNode_; // Owned by `canvas` (see above).
    // The division slider covers 1/1..1/16 (a larger division is typed); it stands above the surface and the fields.
    static constexpr int MaximumSliderDivision = 16;
    // Owned by `canvas` like the nodes above; Shutdown clears them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> dialogScrim_;
    PhantomCore::Borrowed<EditorVisual> dialogVisual_; // On a node of `canvas`, as the scrim.
    bool drawingDialog_{};
    // The theme revision the division slider was styled with (a skin change restyles it).
    std::uint64_t divisionTheme_{};
    static constexpr std::int32_t DivisionSliderZ = 3;
    // The one pointer router of the editor's Canvas: its sliders, fields and the alert (an open alert's scrim takes
    // the pointer from everything under it).
    PhantomCore::Visual2DInputRouter pointer_;
    std::optional<UiAlert> alert_; // On `canvas`, from the constructor until Shutdown.
    AlertPurpose alertPurpose_{};
    std::optional<UiListDialog> list_; // On `canvas`, from Initialize until Shutdown.
    // The open list's apply (EditorListRequest); empty while the window is closed.
    std::function<std::optional<EditError>(std::vector<EditableListRow>)> applyList_;
    EditorShell shell_;
    EditorTextFields fields_;
    // The node the fields live under (above the surface), owned by `canvas`; Shutdown clears it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> fieldsNode_;
    // The fields' keyboard focus. Shutdown resets it while the Canvas is alive.
    PhantomCore::Visual2DKeyboardRouter keyboard_;
    // EngineServices::textInput (null offscreen), which outlives the view.
    PhantomCore::Borrowed<PhantomCore::ITextInputHost> textInput_;
    // Text contents of the last build, reused by the next one while their text and style stay the same.
    EditorTextCache textContents_;
    // Storage reused by every field declaration for its key.
    std::string fieldKey_;
    // Rectangles of this build's fields: a click elsewhere ends typing.
    std::vector<PhantomCore::Rect> fieldRects_;
    // The drawn surface and its press areas, on `canvas` (Shutdown detaches it before the Canvas goes).
    EditorStage stage_;
    editor_layout::Frame frame_{};
    std::optional<PhantomCore::Rect> divisionRect_;
    // The chart's BG (empty when the file is missing) and the song's YMM, looked up on disk once at the start
    // of each content build; Areas hands them to every caller of that build.
    std::optional<std::filesystem::path> buildBackground_, buildMusicMetadata_; // Areas().background, musicMetadata
    bool buildFailed_{};
    bool leaveRequested_{};
    bool findOpen_{};
    struct FindDraft
    {
        NotePattern find, replace;
        PatternScope scope;
        std::vector<PatternMatch> matches;
        std::size_t current{};
        std::uint64_t revision{};
        bool dirty{true};
        // Lane rectangles of this build and the window edge being dragged (lane 0 find, 1 replace).
        std::array<PhantomCore::Rect, 2> lanes{};
        std::optional<std::pair<int, bool>> dragging;
    } find_;
    // True while building layers under a modal (the Curves dialog or the alert).
    bool fieldsCovered_{};
    // Draft of the YME [Interpolation] table; it exists while the Curves dialog is open.
    struct CurvesDraft
    {
        std::map<std::string, std::string, std::less<>> table;
        // Current name -> name in the document, so renamed curves keep their effects.
        std::map<std::string, std::string, std::less<>> origins;
        std::string selected;
    };
    std::optional<CurvesDraft> curves_;
    std::optional<PhantomCore::Point> lastPointer_;
    // The previous left press (QPC ticks, design point) for double-click detection.
    struct PointerPress
    {
        std::int64_t ticks;
        PhantomCore::Point point;
    };
    std::optional<PointerPress> lastPress_;
    [[nodiscard]] bool IsDoubleClick(const PhantomCore::InputState &, PhantomCore::Point);
    bool toggleSelection_{}, rangeSelection_{}, shiftDown_{};
    // The pointer of this Update in the Canvas, as the router takes it; wheel only while the alert is open.
    [[nodiscard]] PhantomCore::PointerInput PointerOf(const PhantomCore::InputState &input, float wheel) const;
    // Ends a press on the editor's own controls (a slider hidden, a failed build, an open menu). An open alert keeps
    // its press and hover: the router is the alert's too.
    void ReleaseControls();
    LiveWindow window_;
};

#pragma once
#include "EditorFindReplace.h"
#include "Presentation/LiveWindow.h"
#include "App/EditorLayoutSettings.h"
#include "EditorLayout.h"
#include "EditorShell.h"
#include "EditorSupport.h"
#include "EditorSurface.h"
#include "EditorTextFields.h"
#include "EditorWorkspace.h"
#include "GameFlow/ChartLoadJob.h"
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

// The editor's screen: the shell (EditorShell: menu bar, tab bar, footer), the modals (alert, Curves, Find/Replace)
// and the order of one frame. The page under the tab bar belongs to the current IEditorTab.
class EditorView final : public IEditorModeDrawing
{
  public:
    // The layers: the surface and over it the parts a tab draws on surfaces of their own (1), fields, the shell's bars
    // (3, EditorShell), the dialog scrim, the dialog's surface and its fields while it is open.
    static constexpr std::int32_t PartsZ = 1, FieldsZ = 2, DialogScrimZ = 4, DialogSurfaceZ = 5, DialogFieldsZ = 6;
    // skin, theme, workers: the game client's, which outlive every Scene and the views they own.
    EditorView(PhantomCore::ScreenVisual2DManager &manager, EditorWorkspace &state, TextCatalog &texts,
               const SkinSetSelection &skin, const UiTheme &theme, ChartLoadWorkers &workers);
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
    // After Update, every frame: the current tab's parts that move on their own (IEditorTab::Advance).
    void Advance(double deltaSeconds);

    // Frame and drawing primitives shared with the tabs (frame coordinates).
    [[nodiscard]] PhantomCore::Rect ToNode(PhantomCore::Rect) const noexcept;
    [[nodiscard]] const editor_layout::Frame &FrameLayout() const noexcept { return frame_; }
    // Compose's places in this build's view and width.
    [[nodiscard]] const editor_layout::ComposePlaces &Places() const noexcept { return places_; }
    // The editor's Canvas, from Initialize until Shutdown.
    [[nodiscard]] PhantomCore::Visual2DCanvas &Canvas() noexcept { return *canvas.Get(); }
    // The chart workers, which compile Preview's play off the frame.
    [[nodiscard]] ChartLoadWorkers &Workers() const noexcept { return workers_; }
    // The engine's renderer, which reads Preview's BG; none before Initialize.
    [[nodiscard]] PhantomCore::Borrowed<PhantomCore::Visual2DRenderSystem> Rendering() const noexcept
    {
        return rendering_;
    }
    // The play screen settings Preview shows the chart with (Option.ini): BG brightness and key beam opacity in
    // percent.
    struct PlayLook
    {
        int backgroundBrightness{100};
        int keyBeamOpacity{100};
        [[nodiscard]] bool operator==(const PlayLook &) const = default;
    };
    void SetPlayLook(const PlayLook look) noexcept { playLook_ = look; }
    [[nodiscard]] const PlayLook &GetPlayLook() const noexcept { return playLook_; }
    // When the chart's BG file (Areas().background) was written, as this build took it: a picture written again under
    // the same name is read again.
    [[nodiscard]] const std::optional<std::filesystem::file_time_type> &BackgroundWritten() const noexcept
    {
        return buildBackgroundWritten_;
    }
    // Whether edits make Preview again (Option.ini [Editor] PreviewLive); the Compose tab's switch turns it.
    [[nodiscard]] bool PreviewLive() const noexcept { return previewLive_; }
    void SetPreviewLive(const bool live) noexcept
    {
        previewLive_ = live;
        state_->RequestRebuild();
    }
    // The height over Compose's divider (Option.ini [Editor] SplitHeight): the dragged one while the divider moves,
    // otherwise the settled one. The Score view keeps it for Realtime.
    [[nodiscard]] int SplitHeight() const noexcept { return draggedSplit_.value_or(splitHeight_); }
    [[nodiscard]] int SettledSplitHeight() const noexcept { return splitHeight_; }
    // Settles the nearest usable height and ends a drag.
    void SetSplitHeight(int height) noexcept;
    // Shows the nearest usable height while the divider is dragged; none shows the settled one again.
    void DragSplit(std::optional<int> height) noexcept;
    // View → Reset layout: the default height and the default effect rows' order.
    void ResetLayout();
    // What took a left press. A double press counts only when both presses were taken by the same target; a press a
    // gesture took (a row's grip, the score's strip, an Alt drag) or a control took is no target's.
    enum class PressTarget : std::uint8_t
    {
        Divider, // Compose's divider under Preview.
        Chart,   // A press the tab's Press takes (the lane, the score, the ruler).
    };
    // Whether the left press of this pointer update is the second of a double press on target: within the system
    // double-click time and a few design pixels of the last press, which target took too. Asking marks this press as
    // target's; none is marked outside the update of a press. A third press starts over.
    [[nodiscard]] bool DoublePressOn(PressTarget target) noexcept;
    // The window's pointer for this Update only (IWindowControl::RequestPointerShape); nothing offscreen.
    void RequestPointerShape(PhantomCore::PointerShape shape) const noexcept;
    void PlaceNode(PhantomCore::Visual2DNode &, PhantomCore::Rect) const;
    // Draws into surface for the time of draw: every drawing call below goes to it.
    template <class Draw> void DrawInto(EditorSurface &surface, const Draw &draw)
    {
        struct Restore
        {
            PhantomCore::Borrowed<EditorSurface> &target;
            PhantomCore::Borrowed<EditorSurface> previous;
            ~Restore() { target = previous; }
        } const restore{target_, target_};
        target_ = surface;
        draw();
    }
    void Label(const PhantomCore::Rect r, std::wstring text, const EditorTextStyle &style = {})
    {
        target_->Label(r, std::move(text), style);
    }
    // The content Label draws for the text and style, for a packet the caller adds to its own visual in this build.
    [[nodiscard]] PhantomCore::TextContentHandle SharedText(const std::wstring_view text, const EditorTextStyle &style)
    {
        return target_->SharedText(text, style);
    }
    void Icon(const PhantomCore::Rect r, const std::wstring_view name, const PhantomCore::Color tint)
    {
        target_->Icon(r, name, tint);
    }
    // Controls run their action after the build, with this view's context (EditorActionContext).
    void Control(const PhantomCore::Rect r, EditorAction action) { target_->Control(r, std::move(action)); }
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
    // One of the tabs, for a test that reads how it drew.
    [[nodiscard]] const IEditorTab &TabOf(const EditorTab tab) const noexcept
    {
        return *tabs_[static_cast<std::size_t>(tab)];
    }
    // True while the last build failed and only the error, tab bar and footer are shown.
    [[nodiscard]] bool BuildFailed() const noexcept { return buildFailed_; }

    // IEditorModeDrawing
    EditorModeAreas Areas() const noexcept override;
    // Ends this build on its failure screen once the content is drawn (Build); the first reason is shown.
    void FailBuild(EditorMessage reason) override
    {
        if (!buildFailure_)
            buildFailure_ = std::move(reason);
    }
    [[nodiscard]] const SkinSetSelection &Skin() const noexcept override { return *skin_; }
    [[nodiscard]] EditorDisplayValues &DisplayValues() noexcept override { return state_->DisplayValues(); }
    // The fonts this view was lent; the tabs draw their own text packets with them.
    [[nodiscard]] const UiFonts &Fonts() const noexcept { return theme_->Fonts(); }
    // The theme this view was lent; a tab makes its engine controls with it.
    [[nodiscard]] const UiTheme &Theme() const noexcept { return *theme_; }
    // The skin's common icon name (Icons.<name>) as an image a control draws (leased once per path, see iconImages_);
    // empty when the skin has no such image.
    [[nodiscard]] PhantomCore::ImageHandle IconImage(std::wstring_view name);
    // The Canvas's overlay layer (a tab's popup menu).
    [[nodiscard]] PhantomCore::Visual2DOverlayLayer &Overlays();
    void Image(const PhantomCore::Rect r, const std::filesystem::path &path, const PhantomCore::Color tint) override
    {
        target_->Image(r, path, tint);
    }
    void CoveredThumbnail(const PhantomCore::Rect r, const std::filesystem::path &image, const PhantomCore::Point offset,
                          const PhantomCore::Color tint) override
    {
        target_->CoveredThumbnail(r, image, offset, tint);
    }
    void TurnedImage(const PhantomCore::Rect r, const std::filesystem::path &path, const PhantomCore::Color tint,
                     const std::uint8_t quarterTurns) override
    {
        target_->TurnedImage(r, path, tint, quarterTurns);
    }
    [[nodiscard]] std::optional<PhantomCore::Size> SkinImageSize(const std::filesystem::path &path) override
    {
        return target_->SkinImageSize(path);
    }
    float PixelScale() const noexcept override { return base_.PixelScale(); }
    void Box(const PhantomCore::Rect r, const PhantomCore::Color color, const float radius = 0) override
    {
        target_->Box(r, color, radius);
    }
    void Text(const PhantomCore::Rect r, std::wstring text, const float size = 20,
              const PhantomCore::Color color = editor_ui::Ink) override
    {
        target_->Text(r, std::move(text), size, color);
    }
    void Region(const PhantomCore::Rect r, std::function<void()> action) override
    {
        target_->Region(r, std::move(action));
    }

  private:
    [[nodiscard]] EditorActionContext ActionContext() noexcept { return {*this, *state_, *texts_}; }
    // The button's face; the caller registers its control.
    void DrawButton(PhantomCore::Rect r, std::wstring text, bool selected);
    [[nodiscard]] IEditorTab &CurrentTab() const noexcept;
    [[nodiscard]] std::optional<PhantomCore::Point> DesignPoint(const PhantomCore::InputState &) const;
    void DrawLetterbox();

    // One build: BeginBuild drops the last build's packets, controls and field declarations; SyncInputControls shows
    // the tabs' inputs and the division slider; EndBuild draws the letterbox and publishes the build. A failed build
    // runs the same three around its error line. The shell is no part of a build: it shows its own numbers.
    void BeginBuild();
    void EndBuild();
    // Takes the chart's files the workspace keeps (EditorWorkspace::ChartFiles) for this build.
    void TakeChartFiles();
    // Reads the chart's files again (Ctrl+L, File > Reload), after asking when there are unsaved edits.
    void Reload();
    void ReloadNow();
    void PlaceCompose() noexcept;
    void BuildContent();
    void SyncInputControls();
    void SyncDivisionSlider();
    // What the shell's buttons run (EditorShellCommands).
    [[nodiscard]] EditorShellCommands ShellCommands();

    void CloseCurves();
    void ApplyCurves();
    // Returns why the name is refused, or nothing once the selected curve has it.
    [[nodiscard]] std::optional<EditorMessage> RenameCurve(const std::string &name);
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
    // Opens the file's folder in Explorer; why it could not goes to the status line.
    void OpenDocumentFolder(const std::filesystem::path &path);
    void UpdateTimelineNavigation(const PhantomCore::InputState &, bool keyboardAllowed, bool pointerAllowed);
    bool UpdateKeyboard(const PhantomCore::InputState &);
    void UpdatePointer(const PhantomCore::UpdateContext &);
    // The action of the topmost press area under point, in frame coordinates.
    [[nodiscard]] std::optional<EditorAction> ActionAt(PhantomCore::Point point) const;
    void StepPlaybackRate(int direction, bool coarse);
    // Save, or Create for a new difficulty. A failure opens the alert (a rejected name or an existing
    // folder goes to the status line); returns whether the document was written (not yet while it asks before
    // deleting records).
    bool SaveDocument();
    void Paste(bool includeBlanks);
    // What stopped a paste or a pattern replacement, for the alert or the status line.
    [[nodiscard]] static EditorMessage RefusalText(const EditorWorkspace::BlockRefusal &refused);
    // Shared alert (UI-02): unsaved changes on leaving, save and paste failures. While it is open it
    // takes the pointer and keys; returns true when the editor should leave.
    enum class AlertPurpose
    {
        Notice,
        Leave,
        // A save that deletes records waits for this answer; the second one leaves the editor after it.
        DeleteRecords,
        DeleteRecordsThenLeave,
        // Reload waits for this answer: discard the unsaved edits and read the files, or cancel.
        Reload
    };
    void ShowAlert(AlertContent content, AlertPurpose purpose);
    void ShowFailure(AlertKind kind, std::string_view titleKey, std::string_view messageKey, std::wstring detail);
    void ConfirmLeave();
    // Before a save that deletes records (DATA-01.15) the editor asks; true when it asked and the save waits for the
    // answer (purpose says what follows it).
    bool AskBeforeDeletingRecords(AlertPurpose purpose);
    // Writes the document now; false when it failed (its own alert says why).
    bool WriteDocument();
    bool UpdateAlert(const PhantomCore::InputState &input);
    // The list window (EditorListWindow.cpp), opened by a mode's request (IEditorContext::EditList). While it is open
    // it takes the pointer and keys like the alert.
    void OpenList(EditorListRequest request);
    void UpdateList(const PhantomCore::InputState &input);
    void TakeListAnswer(UiListDialog::Answer answer);

    // The game owns the screen manager and the texts, which outlive every scene.
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals;
    ChartLoadWorkers &workers_; // The game client's (see the constructor).
    PhantomCore::Borrowed<PhantomCore::Visual2DRenderSystem> rendering_; // The engine's, from Initialize.
    PlayLook playLook_;
    bool previewLive_{true};
    int splitHeight_{DefaultEditorSplitHeight};
    std::optional<int> draggedSplit_;
    // EditorScene declares its workspace before this view, so the workspace is destroyed after it.
    PhantomCore::Borrowed<EditorWorkspace> state_;
    PhantomCore::Borrowed<TextCatalog> texts_;
    // The game client's; it outlives the view (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiTheme> theme_;         // The same.
    // One page per EditorTab, in tab bar order.
    std::array<std::unique_ptr<IEditorTab>, EditorTabCount> tabs_;
    std::uint64_t textRevision_{};
    // The icons controls keep in their styles (IconImage), by path; they last as long as the view's Canvas. Declared
    // before `canvas`; Shutdown ends them after resetting it.
    std::map<std::filesystem::path, PhantomCore::ImageLease> iconImages_;
    // Declared after tabs_: the canvas, whose nodes call back into the tabs, is destroyed first.
    PhantomCore::ScreenCanvasHandle canvas;
    // The nodes and the visual below are owned by `canvas`; Shutdown clears them together with resetting it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> node;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> divisionSliderNode_; // Owned by `canvas` (see above).
    // The division slider (EditorScoreState's slider range) stands above the surface and the fields.
    // Owned by `canvas` like the nodes above; Shutdown clears them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> dialogScrim_;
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
    std::function<std::optional<EditorMessage>(std::vector<EditableListRow>)> applyList_;
    EditorShell shell_;
    EditorTextFields fields_;
    // The node the fields live under (above the surface), owned by `canvas`; Shutdown clears it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> fieldsNode_;
    // The fields' keyboard focus. Shutdown resets it while the Canvas is alive.
    PhantomCore::Visual2DKeyboardRouter keyboard_;
    // EngineServices::textInput (null offscreen), which outlives the view.
    PhantomCore::Borrowed<PhantomCore::ITextInputHost> textInput_;
    // EngineServices::windowControl (null offscreen), which outlives the view.
    PhantomCore::Borrowed<PhantomCore::IWindowControl> windowControl_;
    // Storage reused by every field declaration for its key.
    std::string fieldKey_;
    // Rectangles of this build's fields: a click elsewhere ends typing.
    std::vector<PhantomCore::Rect> fieldRects_;
    // What the view draws: the surface under the shell, and the open dialog's above the scrim. Both stand on nodes of
    // `canvas` (Shutdown detaches them before it goes).
    EditorSurface base_, dialog_;
    // The surface the drawing calls go to (DrawInto); one of this view's or of a tab's, which lives as long.
    PhantomCore::Borrowed<EditorSurface> target_;
    editor_layout::Frame frame_{};
    editor_layout::ComposePlaces places_{};
    std::optional<PhantomCore::Rect> divisionRect_;
    // The chart's BG (empty when the file is missing), when it was written, and the song's YMM, as the workspace kept
    // them (ChartFiles) at the start of each content build; Areas hands them to every caller of that build.
    std::optional<std::filesystem::path> buildBackground_, buildMusicMetadata_; // Areas().background, musicMetadata
    std::optional<std::filesystem::file_time_type> buildBackgroundWritten_;
    bool buildFailed_{};
    // Why this build fails, from a drawing call (FailBuild) or a chart query that threw; reset as each build begins.
    std::optional<EditorMessage> buildFailure_;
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
        std::optional<PressTarget> target;
    };
    std::optional<PointerPress> lastPress_;
    // The target of the last press when this update's left press came close enough after it; none otherwise.
    std::optional<PressTarget> pairedTarget_;
    // True in the update of a left press (DoublePressOn marks it then).
    bool pressedNow_{};
    // Keeps this update's left press as the last one and finds whether it came close after the one before.
    void RecordPress(const PhantomCore::InputState &, PhantomCore::Point);
    bool toggleSelection_{}, rangeSelection_{}, shiftDown_{};
    // The pointer of this Update in the Canvas, as the router takes it; wheel only while the alert is open.
    [[nodiscard]] PhantomCore::PointerInput PointerOf(const PhantomCore::InputState &input, float wheel) const;
    // Ends a press on the editor's own controls (a slider hidden, a failed build, an open menu). An open alert keeps
    // its press and hover: the router is the alert's too.
    void ReleaseControls();
    LiveWindow window_;
};

#pragma once
#include "../EditorRevisions.h"
#include "../EditorSurface.h"
#include "Channels/AudioEffectsChannel.h"
#include "Channels/HitSoundsChannel.h"
#include "Channels/ScrollSpeedChannel.h"
#include "Channels/TimingChannel.h"
#include "Channels/VolumeChannel.h"
#include "Channels/ZonesChannel.h"
#include "../EditorModeForm.h"
#include "EditorFormTab.h"
#include "EditorNotesSpacing.h"
#include "EditorPreviewPane.h"
#include <array>
#include <optional>

// Compose: the tools, the top centre and the Inspector over the time axis with its heads and the chosen effect row's
// list; the score in place of the top centre and the time axis (editor_layout::ComposePlaces). The Preview view shows
// Preview's play in the top centre, with the tools off; only it makes the play again. The controls are engine controls on the
// tab's forms. What is drawn has a surface per part (the tools' strip, the chart, the list, Preview), each redrawn only
// when its own numbers moved. Each effect row (Channels/) owns its head, graph, list and Inspector form. A right press
// on a tool button with variants opens them as an engine popup menu.
class EditorComposeTab final : public EditorFormTab
{
  public:
    // visuals: the game's, which outlives every scene.
    EditorComposeTab(EditorView &view, EditorWorkspace &state, TextCatalog &texts,
                     PhantomCore::ScreenVisual2DManager &visuals) noexcept;
    // channels_ points into this tab's own members.
    EditorComposeTab(const EditorComposeTab &) = delete;
    EditorComposeTab &operator=(const EditorComposeTab &) = delete;
    [[nodiscard]] std::string_view CaptionKey() const noexcept override { return "Editor.tabs.0"; }
    void Initialize(PhantomCore::Visual2DNode &editorNode) override;
    void Shutdown() noexcept override;
    void Resize() override;
    void Show(bool current) override;
    void BuildFailed() noexcept override;
    void Build() override;
    void Advance(double deltaSeconds) override;
    void UpdateKeys(const PhantomCore::InputState &input) override;
    // Alt+↑/↓ moves the chosen effect row up or down.
    void UpdateAltKeys(const PhantomCore::InputState &input) override;
    // Escape ends a row being moved (the order stays) or a divider being dragged (the settled height comes back).
    [[nodiscard]] bool CancelGesture() noexcept override;
    // A right press on an effect row's head opens its menu at the release.
    [[nodiscard]] bool TakesRightPress(PhantomCore::Point point) const override;
    void UpdateTypingKeys(const PhantomCore::InputState &input) override;
    void Wheel(int direction, std::optional<PhantomCore::Point> point, bool control) override;
    bool UpdatePointer(const PhantomCore::InputState &input, PhantomCore::Point point) override;
    [[nodiscard]] std::optional<EditorAction> ActionAt(PhantomCore::Point point) const override;
    void Press(const PhantomCore::InputState &input, PhantomCore::Point point, bool doubleClick) override;
    [[nodiscard]] Answer Handle(const PhantomCore::Action &action, const EditorActionContext &context) override;
    [[nodiscard]] std::optional<EditorMessage> UpdateFields(const EditorActionContext &context) override;
    [[nodiscard]] bool Editing() const override;
    // The drawn parts, in the order a press asks them; how many times each was drawn (a test sees that unrelated
    // changes leave a part alone).
    enum class Part : std::uint8_t
    {
        Tools,   // The mode's strip: Mode, Layout.
        Chart,   // The time axis or the score: Time, Document, Selection, Layout, Score, Mode.
        Edit,    // Realtime's edit area (the mode's, in the centre): as Chart.
        List,    // The chosen row's list: Time (the cursor's rows), Document, Selection, Layout, Lists.
        Count,
    };
    [[nodiscard]] std::size_t Redraws(const Part part) const noexcept { return parts_.Redraws(part); }
    // The divider under Preview as the pointer finds it (EditorComposeSplit.cpp): what its grip shows.
    enum class SplitState : std::uint8_t
    {
        Rest,
        Hovered,
        Dragged,
    };
    [[nodiscard]] SplitState Split() const noexcept;
    // Preview (a test reads its play).
    [[nodiscard]] const EditorPreviewPane &Preview() const noexcept { return preview_; }
    // The Inspector's form (a test reads and presses it).
    [[nodiscard]] EditorForm &Inspector() noexcept { return *inspector_; }

  private:
    // The tool rows' controls and the heads, declared once (again after a skin change).
    void Declare();
    void DeclareTools();
    // The heads in the workspace's row order, and the moved row's ghost and drop line over them.
    void DeclareHeads();
    // An effect row's order: its head's grip drags it (UpdateRowDrag), a right press on its head lists Up, Down and
    // Reset (released over the same head), Alt+↑/↓ moves the chosen one. Moving shows the row's ghost under the pointer
    // and a gold line where it would go; releasing outside the heads, Escape, another view or tab, or Shutdown cancel.
    [[nodiscard]] bool UpdateRowDrag(const PhantomCore::InputState &input, PhantomCore::Point point);
    [[nodiscard]] bool UpdateRowMenu(const PhantomCore::InputState &input, PhantomCore::Point point);
    // The index from the top of the effect row head under point; none off the heads.
    [[nodiscard]] std::optional<std::size_t> HeadAt(PhantomCore::Point point) const;
    // The head of the effect row index from the top in the workspace's order (heads of bundle rows are taller).
    [[nodiscard]] PhantomCore::Rect HeadOf(std::size_t index) const noexcept;
    // The top of the gap above head index (under the last head for the row count), and the gap nearest y.
    [[nodiscard]] float GapY(std::size_t gap) const noexcept;
    [[nodiscard]] std::size_t NearestGap(float y) const noexcept;
    void OpenRowMenu(EditorPanel row, PhantomCore::Rect head);
    // Opens a popup menu below at, from the form's anchor placed there; 0 when it could not open.
    PhantomCore::OverlayId OpenMenuBelow(EditorForm::Id anchor, PhantomCore::Rect at,
                                         const std::vector<PhantomCore::PopupMenuItem> &items);
    void ChooseRowMenuItem(EditorPanel row, std::size_t item);
    void CloseRowMenu() noexcept;
    void CancelRowDrag() noexcept;
    // The divider under Preview (Realtime, EditorComposeSplit.cpp): a drag moves it by 8-pixel steps and Preview, the
    // lane and the effect rows follow at once; the release settles it (saved), a double press gives the default.
    // Escape, another view or tab, a release missed away from the window, or Shutdown put the settled height back.
    // While the pointer is on it or drags it, the window's pointer is the up-and-down arrow.
    [[nodiscard]] bool UpdateSplit(const PhantomCore::InputState &input, PhantomCore::Point point);
    // The hover, the press and the drag of UpdateSplit.
    [[nodiscard]] bool FollowSplit(const PhantomCore::InputState &input, PhantomCore::Point point);
    void CancelSplitDrag() noexcept;
    // The grip's look: dragged (with a line across), hovered, or at rest.
    void ShowSplit() noexcept;
    [[nodiscard]] IComposeChannel &ChannelOf(EditorPanel row) const;
    void ForgetAll() noexcept;
    // The surfaces' clips and Preview's place for the current view.
    void PlaceParts();
    void ShowTools();
    void ShowLineBreak();
    void ShowHeads();
    void ShowInspector();
    // The fills under the tools, the heads and the Inspector: drawn on the view's surface.
    void DrawPanels();
    void DrawToolStrip();
    // The chart's surface: the ruler, the strip and the chosen row's graph, or the score.
    void DrawTimeAxis();
    void DrawRuler(const EditorTimeAxis &axis);
    void DrawStrip(const EditorTimeAxis &axis);
    // The rules between the effect rows (EDIT-01.23): where they stand, and their part across the graph (the heads'
    // part is a form box, DeclareHeads).
    [[nodiscard]] std::array<float, editor_layout::EffectRows.size() - 1> RowRuleYs(
        const editor_layout::ComposePlaces &places) const;
    void DrawRowRules();
    // In Realtime, the gold frame on the ruler around the span the mode's edit area shows.
    void DrawShownRange(const EditorTimeAxis &axis);
    void DrawCutsAndRange(const EditorTimeAxis &axis);
    // Preview's switch shows whether edits make it again (Preview view only).
    void ShowPreviewLive();
    [[nodiscard]] IComposeChannel &Row() const;
    // The cursor's position at 1/1024-note steps, for the head values, or why it has none.
    [[nodiscard]] std::variant<MusicalPosition, EditError> HeadPosition() const;
    // The score's strip (Score view): the rail over the zoom buttons, and the thumb on it for the mode's scroll.
    [[nodiscard]] PhantomCore::Rect StripRail() const;
    [[nodiscard]] static PhantomCore::Rect StripThumb(const EditorScoreScroll &scroll, PhantomCore::Rect rail,
                                                      const PhantomCore::ScrollbarStyle &style);
    void DrawStrip();
    [[nodiscard]] std::wstring SelectionText() const;
    [[nodiscard]] bool OverLane(std::optional<PhantomCore::Point> point) const;
    void StepDivision(int direction);
    void ShowZoom();
    // A drag on the strip's rail or an Alt press on the score: it moves the score's view until the release.
    bool UpdateScoreView(const PhantomCore::InputState &input, PhantomCore::Point point);

    EditorNotesSpacing notesSpacing_;
    TimingChannel timing_;
    ScrollSpeedChannel scrollSpeed_;
    VolumeChannel volume_;
    AudioEffectsChannel audioEffects_;
    HitSoundsChannel hitSounds_;
    ZonesChannel zones_;
    // The rows above in editor_layout::EffectRows order (borrowed from this tab's own members).
    const std::array<IComposeChannel *, editor_layout::EffectRows.size()> channels_;

    struct Tools
    {
        EditorForm::Id beatCaption, division, prefix, customDivision, lineBreak, selection, zoomIn, zoomOut,
            previewLive, rowMenuAnchor;
    };
    Tools tools_{};
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    // On the Canvas from Initialize until Shutdown: the surfaces' nodes, and the heads' (Realtime only) and the
    // Inspector's under the form's.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> toolsNode_, chartNode_, listNode_, stripNode_, editNode_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> headsNode_, inspectorNode_, inspectorArtNode_;
    EditorSurface toolStrip_, chart_, list_, strip_;
    // Over the Inspector's controls: the pictures a mode draws on its blank ones.
    EditorSurface inspectorArt_;
    // Realtime's edit area, which the mode draws (IEditorMode::DrawChart).
    EditorSurface edit_;
    EditorPreviewPane preview_;
    std::optional<bool> shownLive_; // What Preview's switch shows; none before it shows anything.
    std::optional<EditorForm> heads_, inspector_;
    // The Inspector's form as the mode is lent it while the notes are edited; it borrows the form.
    std::optional<EditorModeForm> noteForm_;
    EditorForm::Id rulerPosition_{};
    // What the Inspector's form was last shown for (an effect row, or the notes); it starts empty for another.
    std::optional<EditorPanel> inspected_;
    EditorPartWatches<Part> parts_;
    // Beat follows the view and the division, the selection's text the selected notes; Line break the cursor's
    // measure; the heads the time, the document, the chosen row and the spacing; the Inspector the draft, the selected
    // rows or notes, and the chart's length.
    EditorRevisionWatch toolsWatch_{EditorChange::Layout, EditorChange::Score, EditorChange::Selection,
                                    EditorChange::Document};
    EditorRevisionWatch lineBreakWatch_{EditorChange::Time, EditorChange::Document, EditorChange::Layout};
    EditorRevisionWatch headsWatch_{EditorChange::Time, EditorChange::Document, EditorChange::Layout,
                                    EditorChange::Score};
    EditorRevisionWatch inspectorWatch_{EditorChange::Document, EditorChange::Selection, EditorChange::Layout,
                                        EditorChange::Forms, EditorChange::Timeline};
    // A row's head pressed on its grip: the row and where the press was; moving once it went past DragThreshold.
    struct RowDrag
    {
        EditorPanel row{};
        float startY{};
        bool moving{};
    };
    std::optional<RowDrag> rowDrag_;
    // On the heads' form: the veil over the moved row's head, the row's ghost (its edge, fill and caption) and the drop
    // line.
    struct RowGhost
    {
        EditorForm::Id veil, edge, fill, caption;
    };
    RowGhost rowGhost_{};
    EditorForm::Id dropLine_{};
    // Shows the ghost at rect with row's caption and the veil over row's head, or hides them with the drop line.
    void ShowRowGhost(EditorPanel row, PhantomCore::Rect at);
    void HideRowMarks() noexcept;
    // The order and the divider height the heads were declared for; another declares them again.
    EditorRowOrder headsOrder_;
    int headsSplit_{};
    // A press on the divider: the settled height and where the press was.
    struct SplitDrag
    {
        int pressed{};
        float startY{};
    };
    std::optional<SplitDrag> splitDrag_;
    bool splitHovered_{};
    // On the heads' form: the line across while dragged, the grip's ring and the grip in each look.
    struct SplitMarks
    {
        EditorForm::Id line, ring, rest, hovered, dragged;
    };
    SplitMarks splitMarks_{};
    // The open row menu: its row and its overlay; and the row a right press began over.
    struct RowMenu
    {
        EditorPanel row{};
        PhantomCore::OverlayId overlay{};
    };
    std::optional<RowMenu> rowMenu_;
    std::optional<EditorPanel> rightPressRow_;
    // A press that moves the score's view: on the strip's rail (grab: from the thumb's top to the pointer) or an Alt
    // press on the score (moved: past DragThreshold).
    struct ScoreDrag
    {
        bool rail{};
        PhantomCore::Point start, last;
        float grab{};
        bool moved{};
    };
    std::optional<ScoreDrag> scoreDrag_;
    // The thumb's look as drawn (under the pointer, held), and as it is now.
    struct ThumbState
    {
        bool hovered{}, held{};
        bool operator==(const ThumbState &) const = default;
    };
    ThumbState thumb_, drawnThumb_;
};

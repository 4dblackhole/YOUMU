#include "App/AssetPaths.h"
#include "Presentation/DisplayText.h"
#include "../EditorTime.h"
#include "../EditorTimeAxis.h"
#include "EditorComposeTab.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <utility>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;

namespace
{
    // The options column beside the tool strips, under the mode's tool name and variants: the Beat row (its caption,
    // the division, then 1/ and the field for any division 1..1024, which shows one off the slider), the slider, Line
    // break and the selection's range.
    constexpr float Pad = layout::SidePadding, Left = layout::ToolOptionsX, Width = layout::ToolOptionsWidth;
    constexpr float BeatTop = layout::BeatTop, BeatHeight = 24;
    constexpr float BeatCaptionWidth = 36, DivisionWidth = 60, PrefixWidth = 16, FieldWidth = 48, FieldHeight = 22;
    constexpr float SliderTop = BeatTop + BeatHeight + Pad, SliderHeight = 18;
    constexpr float LineBreakTop = SliderTop + SliderHeight + Pad, LineBreakWidth = 132, LineBreakHeight = 24;
    constexpr float SelectionTop = LineBreakTop + LineBreakHeight + Pad, SelectionHeight = 16;
    // Notes and Spacing (EditorNotesSpacing) under the selection's line.
    constexpr float NotesTop = SelectionTop + SelectionHeight + Pad, NotesHeight = EditorNotesSpacing::Height;
    constexpr float PositionInset = 8;
    // Preview's switch in its picture's top-right corner.
    constexpr float PreviewLiveWidth = 56, PreviewLiveHeight = 22, PreviewLiveInset = 8;
    // The cursor's row on the score's strip: a gold line inset from the strip's sides.
    constexpr float StripNowInset = 4, StripNowHeight = 2;
    constexpr Color PanelFill = ui_colors::theme::EditorPanel;

    // The cursor's grid position (the one a step moves from): its measure and the reduced whole-note fraction in it.
    std::wstring PositionLabel(const MusicalPosition position)
    {
        return std::format(L"{} · {}", position.measure + 1, utf8::ToWideLossy(Fraction(position.fraction)));
    }
} // namespace

EditorComposeTab::EditorComposeTab(EditorView &view, EditorWorkspace &state, TextCatalog &texts,
                                   ScreenVisual2DManager &visuals) noexcept
    : EditorFormTab(view, state, texts), notesSpacing_(view, state, texts), timing_(view, state, texts),
      scrollSpeed_(view, state, texts), volume_(view, state, texts), audioEffects_(view, state, texts),
      hitSounds_(view, state, texts), zones_(view, state, texts),
      channels_{&timing_, &scrollSpeed_, &volume_, &audioEffects_, &hitSounds_, &zones_}, visuals_(visuals),
      toolStrip_(view.Skin(), view.Fonts(), view.DisplayValues()), chart_(view.Skin(), view.Fonts(), view.DisplayValues()),
      list_(view.Skin(), view.Fonts(), view.DisplayValues()), strip_(view.Skin(), view.Fonts(), view.DisplayValues()),
      inspectorArt_(view.Skin(), view.Fonts(), view.DisplayValues()), edit_(view.Skin(), view.Fonts(), view.DisplayValues()),
      preview_(view.Skin(), view.Fonts(), view.Workers()),
      parts_{{EditorRevisionWatch{EditorChange::Mode, EditorChange::Layout},
              EditorRevisionWatch{EditorChange::Time, EditorChange::Document, EditorChange::Selection,
                                  EditorChange::Layout, EditorChange::Score, EditorChange::Mode},
              EditorRevisionWatch{EditorChange::Time, EditorChange::Document, EditorChange::Selection,
                                  EditorChange::Layout, EditorChange::Score, EditorChange::Mode},
              EditorRevisionWatch{EditorChange::Time, EditorChange::Document, EditorChange::Selection,
                                  EditorChange::Layout, EditorChange::Lists}}}
{
}

void EditorComposeTab::Initialize(Visual2DNode &editorNode)
{
    // Over the view's surface, under the forms. Preview first: the other parts never lie under it.
    preview_.Initialize(*visuals_, *texts_, view_->Canvas(), editorNode, EditorView::PartsZ);
    const auto surface = [&](EditorSurface &target, std::string name) -> Visual2DNode & {
        Visual2DNode &node = editorNode.CreateChild(std::move(name));
        node.SetZIndex(EditorView::PartsZ);
        target.Attach(*visuals_, node);
        return node;
    };
    chartNode_ = surface(chart_, "Compose.Chart");
    editNode_ = surface(edit_, "Compose.Edit");
    listNode_ = surface(list_, "Compose.List");
    stripNode_ = surface(strip_, "Compose.Strip");
    toolsNode_ = surface(toolStrip_, "Compose.Tools");
    InitializeForm(editorNode, "Compose.Form");
    headsNode_ = FormNode().CreateChild("Compose.Heads");
    inspectorNode_ = FormNode().CreateChild("Compose.Inspector");
    heads_.emplace(view_->Theme(), *headsNode_);
    inspector_.emplace(view_->Theme(), *inspectorNode_);
    noteForm_.emplace(*inspector_, view_->Theme(), *view_);
    inspectorArtNode_ = inspectorNode_->CreateChild("Compose.Inspector.Art");
    inspectorArtNode_->SetZIndex(1);
    inspectorArt_.Attach(*visuals_, *inspectorArtNode_);
    // Sized first: a form places its controls from its node's top-left.
    Resize();
    Declare();
}

void EditorComposeTab::ForgetAll() noexcept
{
    for (EditorRevisionWatch *watch : {&toolsWatch_, &lineBreakWatch_, &headsWatch_, &inspectorWatch_})
        watch->Forget();
    parts_.Forget();
}

void EditorComposeTab::Declare()
{
    DeclareTools();
    DeclareHeads();
    ForgetAll();
}

void EditorComposeTab::DeclareHeads()
{
    headsSplit_ = view_->SplitHeight();
    const auto places = layout::RealtimePlaces(view_->FrameLayout().width, static_cast<float>(headsSplit_));
    const auto &looks = view_->Theme().Compose();
    notesSpacing_.Declare(*heads_, {Left, layout::BodyTop + NotesTop, Width, NotesHeight});
    headsOrder_ = state_->RowOrder();
    for (std::size_t index = 0; index < channels_.size(); ++index)
        ChannelOf(state_->RowAt(index)).DeclareHead(*heads_, places.EffectHead(headsOrder_, index));
    // The rules between the rows over their heads; the graph's part is drawn with the chart (DrawRowRules).
    for (const float y : RowRuleYs(places))
        static_cast<void>(heads_->Box({places.heads.x, y - looks.rowRuleWidth * .5F, places.heads.width,
                                       looks.rowRuleWidth},
                                      looks.rowRule));
    rulerPosition_ =
        heads_->Label({places.heads.x, places.ruler.y, places.heads.width - PositionInset, places.ruler.height}, L"",
                      looks.rulerPosition, TextAlignment::Trailing);
    // The divider's marks over everything under it (Preview, the ruler, the panels).
    const Rect &grip = places.splitGrip;
    constexpr float Ring = 1, LineHeight = 2;
    splitMarks_.line =
        heads_->Box({0, places.ruler.y - LineHeight * .5F, view_->FrameLayout().width, LineHeight}, theme::Sun);
    splitMarks_.ring =
        heads_->Box({grip.x - Ring, grip.y - Ring, grip.width + Ring * 2, grip.height + Ring * 2}, looks.splitRing);
    splitMarks_.rest = heads_->Box(grip, looks.splitGrip);
    splitMarks_.hovered = heads_->Box(grip, theme::Brand);
    splitMarks_.dragged = heads_->Box(grip, theme::Sun);
    ShowSplit();
    // Over the heads, shown while a row moves (UpdateRowDrag).
    rowDrag_.reset();
    rowGhost_ = {heads_->Box({}, looks.headMoved), heads_->Box({}, looks.headGhostEdge), heads_->Box({}, looks.headGhost),
                 heads_->Label({}, L"", looks.headCaption)};
    dropLine_ = heads_->Box({}, theme::Sun);
    HideRowMarks();
}

void EditorComposeTab::DeclareTools()
{
    EditorForm &form = FormOf();
    const auto &looks = view_->Theme().Compose();
    const float top = layout::BodyTop + BeatTop, right = Left + Width;
    tools_.beatCaption = form.Label({Left, top, BeatCaptionWidth, BeatHeight}, L"", looks.beatCaption);
    tools_.division = form.Label({Left + BeatCaptionWidth, top, DivisionWidth, BeatHeight}, L"", looks.beatValue);
    tools_.prefix =
        form.Label({right - FieldWidth - PrefixWidth, top, PrefixWidth, BeatHeight}, L"1/", looks.beatPrefix);
    tools_.customDivision =
        form.Field({right - FieldWidth, top + (BeatHeight - FieldHeight) * .5F, FieldWidth, FieldHeight}, L"", true,
                   [](const EditorActionContext &context, const std::string &typed) -> std::optional<EditorMessage>
                   {
                       if (typed.empty())
                           return std::nullopt;
                       const auto division = ParseInteger(typed);
                       if (const auto *rejected = std::get_if<EditorMessage>(&division))
                           return *rejected;
                       if (auto refused = EditorScoreState::CheckDivision(std::get<std::int64_t>(division)))
                           return refused;
                       if (auto refused = context.state.SetDivision(std::get<std::int64_t>(division)))
                           return refused;
                       return std::nullopt;
                   });
    tools_.lineBreak = form.Button({Left, layout::BodyTop + LineBreakTop, LineBreakWidth, LineBreakHeight}, L"",
                                   looks.toggle, [](const EditorActionContext &context) {
                                       context.state.ReportRefusal(context.state.ToggleSystemBreak());
                                   });
    tools_.selection =
        form.Label({Left, layout::BodyTop + SelectionTop, Width, SelectionHeight}, L"", looks.selection);
    // Where an effect row's menu opens: placed over its head (OpenRowMenu); it shows nothing.
    tools_.rowMenuAnchor = form.Box({}, {0, 0, 0, 0});
    // The score's zoom steps under its strip (placed with the strip, PlaceParts).
    const auto zoom = [&](const std::wstring_view caption, const int direction) {
        return form.Button({}, std::wstring(caption), looks.toggle, [direction](const EditorActionContext &context) {
            context.state.Mode().ZoomScoreView(context.state, direction, std::nullopt);
        });
    };
    tools_.zoomIn = zoom(display_text::Plus, 1);
    tools_.zoomOut = zoom(display_text::Minus, -1);
    // Preview's switch, in the corner of its picture (placed with Preview, PlaceParts).
    tools_.previewLive = form.Button({}, L"", looks.toggle, [](const EditorActionContext &context) {
        context.view.SetPreviewLive(!context.view.PreviewLive());
    });
    shownLive_.reset();
}

void EditorComposeTab::Shutdown() noexcept
{
    CloseRowMenu();
    rowDrag_.reset();
    heads_.reset();
    // The note rows' callbacks borrow noteForm_, which borrows the form: the rows go first.
    if (inspector_)
        inspector_->Reset();
    noteForm_.reset();
    inspector_.reset();
    inspected_.reset();
    headsNode_.Reset();
    inspectorArtNode_.Reset();
    inspectorNode_.Reset();
    tools_ = {};
    for (EditorSurface *surface : {&toolStrip_, &chart_, &list_, &strip_, &inspectorArt_, &edit_})
        surface->Detach();
    preview_.Shutdown();
    toolsNode_.Reset();
    chartNode_.Reset();
    editNode_.Reset();
    listNode_.Reset();
    stripNode_.Reset();
    scoreDrag_.reset();
    splitDrag_.reset();
    splitHovered_ = false;
    EditorFormTab::Shutdown();
}

void EditorComposeTab::Resize()
{
    PlaceForm({0, 0, view_->FrameLayout().width, layout::Height});
    if (headsNode_ != nullptr)
    {
        const Size size = FormNode().NodeSize();
        headsNode_->SetBounds({0, 0, size.width, size.height});
        inspectorNode_->SetBounds({0, 0, size.width, size.height});
        // A surface's node stands at the middle of its space.
        inspectorArtNode_->SetBounds({size.width * .5F, size.height * .5F, 0, 0});
        for (EditorSurface *surface : {&toolStrip_, &chart_, &list_, &strip_, &inspectorArt_, &edit_})
            surface->SetSpace({view_->FrameLayout().width, layout::Height}, PixelScale());
        // The Inspector's controls stand at its right edge, which the width moves.
        inspector_->Reset();
        inspected_.reset();
    }
    ForgetAll();
}

void EditorComposeTab::PlaceParts()
{
    const auto &places = view_->Places();
    const bool realtime = state_->Score().TimeAxisShown(), play = state_->Score().PlayShown();
    chartNode_->SetClipRect(chart_.ToNode(realtime ? places.TimeAxis() : places.score));
    // The mode's edit area in the centre, in Realtime (Preview shows the play there instead).
    editNode_->SetClipRect(edit_.ToNode(places.centre));
    editNode_->SetVisible(realtime && !play);
    listNode_->SetVisible(realtime);
    stripNode_->SetVisible(!realtime);
    const Rect &strip = places.scoreStrip;
    const float step = layout::ScoreStripWidth;
    FormOf().Place(tools_.zoomIn, {strip.x, strip.y + strip.height - step * 2, step, step});
    FormOf().Place(tools_.zoomOut, {strip.x, strip.y + strip.height - step, step, step});
    FormOf().SetVisible(tools_.zoomIn, !realtime);
    FormOf().SetVisible(tools_.zoomOut, !realtime);
    if (realtime)
    {
        scoreDrag_.reset();
    }
    else
    {
        CancelRowDrag();
        CancelSplitDrag();
    }
    preview_.SetVisible(play);
    if (play)
        preview_.Place(chart_.ToNode(places.centre), chart_.ToNode(places.preview), PixelScale());
    const Rect &picture = places.preview;
    FormOf().Place(tools_.previewLive, {picture.x + picture.width - PreviewLiveWidth - PreviewLiveInset,
                                         picture.y + PreviewLiveInset, PreviewLiveWidth, PreviewLiveHeight});
    FormOf().SetVisible(tools_.previewLive, play);
    headsNode_->SetVisible(realtime);
}

void EditorComposeTab::Show(const bool current)
{
    EditorFormTab::Show(current);
    if (chartNode_ == nullptr)
        return;
    for (Visual2DNode *node : {toolsNode_.Get(), chartNode_.Get(), listNode_.Get(), stripNode_.Get()})
        node->SetVisible(current);
    editNode_->SetVisible(current && state_->Score().View() == ComposeView::Realtime);
    preview_.SetVisible(current && state_->Score().PlayShown());
    if (!current)
    {
        CloseRowMenu();
        CancelRowDrag();
        CancelSplitDrag();
        scoreDrag_.reset();
    }
}

void EditorComposeTab::BuildFailed() noexcept
{
    EditorFormTab::BuildFailed();
    for (Visual2DNode *node : {toolsNode_.Get(), chartNode_.Get(), listNode_.Get(), stripNode_.Get(), editNode_.Get()})
        node->SetVisible(false);
    preview_.SetVisible(false);
    // A part whose redraw was cut short starts again at the next build.
    ForgetAll();
}

void EditorComposeTab::Build()
{
    if (Restyled())
    {
        // The menu's anchor went with the form, which closed the menu.
        rowMenu_.reset();
        heads_->Reset();
        inspector_->Reset();
        Declare();
    }
    else if (headsOrder_ != state_->RowOrder() || headsSplit_ != view_->SplitHeight())
    {
        // The heads take their new places, and after the divider moved the Inspector's controls their new bottom; what
        // they show comes again below.
        if (headsSplit_ != view_->SplitHeight())
        {
            inspector_->Reset();
            inspected_.reset();
            inspectorWatch_.Forget();
        }
        heads_->Reset();
        DeclareHeads();
        headsWatch_.Forget();
    }
    PlaceParts();
    DrawPanels();
    const auto &revisions = state_->Revisions();
    const auto texts = texts_->Revision();
    const float width = view_->FrameLayout().width;
    const auto redraw = [&](const Part part, EditorSurface &surface, const auto &draw) {
        if (!parts_.Moved(part, revisions, texts, width))
            return false;
        surface.Begin();
        view_->DrawInto(surface, draw);
        surface.End();
        return true;
    };
    const bool realtime = state_->Score().TimeAxisShown();
    redraw(Part::Tools, toolStrip_, [this] { DrawToolStrip(); });
    // The mode's edit area first: the ruler frames the span it shows.
    if (state_->Score().View() == ComposeView::Realtime)
        redraw(Part::Edit, edit_, [this] { state_->Mode().DrawChart(*view_, *state_, *texts_); });
    const bool chartDrawn = redraw(Part::Chart, chart_, [&] {
        if (realtime)
            DrawTimeAxis();
        else
            state_->Mode().DrawChart(*view_, *state_, *texts_);
    });
    // The strip shows the scroll the score's draw left, and the thumb's look under the pointer.
    if (!realtime && (chartDrawn || thumb_ != drawnThumb_))
    {
        DrawStrip();
        ShowZoom();
    }
    if (realtime)
    {
        redraw(Part::List, list_, [this] { Row().DrawList(view_->Places().list); });
    }
    // The engine slider (UiTheme::Editor().division): its 6-wide thumb's middle travels over the row's width.
    view_->PlaceDivisionSlider({Left, layout::BodyTop + SliderTop, Width, SliderHeight});

    // A menu the overlay layer closed by itself (a tier closed under it) is gone.
    if (rowMenu_.has_value() && !view_->Overlays().IsOpen(rowMenu_->overlay))
        rowMenu_.reset();
    // The controls show again only when what they show changed.
    if (toolsWatch_.Moved(revisions, texts, width))
        ShowTools();
    if (lineBreakWatch_.Moved(revisions, texts, width))
        ShowLineBreak();
    if (realtime && headsWatch_.Moved(revisions, texts, width))
        ShowHeads();
    if (inspectorWatch_.Moved(revisions, texts, width))
        ShowInspector();
}

bool EditorComposeTab::OverLane(const std::optional<Point> point) const
{
    // The realtime ruler and the mode's edit area; the score has neither, and Preview shows its play in the centre.
    const auto &places = view_->Places();
    const bool realtime = state_->Score().View() == ComposeView::Realtime;
    const bool over = point && (places.ruler.Contains(*point) || places.centre.Contains(*point));
    return realtime && over;
}

void EditorComposeTab::StepDivision(const int direction)
{
    // The field's range bounds it (1..1024): a step past either end does nothing.
    const std::int64_t next = static_cast<std::int64_t>(state_->Score().division) + direction;
    if (!EditorScoreState::CheckDivision(next))
        state_->ReportRefusal(state_->SetDivision(next));
}

IComposeChannel &EditorComposeTab::Row() const
{
    return ChannelOf(state_->Row());
}

IComposeChannel &EditorComposeTab::ChannelOf(const EditorPanel row) const
{
    const auto found = std::ranges::find(layout::EffectRows, row);
    return *channels_[static_cast<std::size_t>(found - layout::EffectRows.begin())];
}

void EditorComposeTab::ShowInspector()
{
    const EditorPanel panel = state_->InspectedRow().value_or(EditorPanel::Notes);
    if (inspected_ != panel)
        inspector_->Reset();
    inspected_ = panel;
    inspectorArt_.Begin();
    if (panel == EditorPanel::Notes)
    {
        state_->Mode().ShowNotePanel(*noteForm_, *state_, *texts_);
        state_->Mode().DrawNotePanel(inspectorArt_);
        if (auto failed = inspectorArt_.TakeFailure())
            view_->FailBuild(std::move(*failed));
    }
    else
    {
        const Rect &at = view_->Places().inspector;
        Row().ShowPanel(*inspector_, {at.x + Pad, at.y + Pad, at.width - Pad * 2, at.height - Pad * 2});
    }
    inspectorArt_.End();
}

void EditorComposeTab::ShowTools()
{
    EditorForm &form = FormOf();
    form.SetText(tools_.beatCaption, std::wstring(Texts().beatDivider));
    form.SetText(tools_.division, L"1/" + std::to_wstring(state_->Score().division));
    const bool custom = !EditorScoreState::OnSlider(state_->Score().division);
    form.SetText(tools_.customDivision, custom ? std::to_wstring(state_->Score().division) : L"");
    form.SetEnabled(tools_.lineBreak, state_->Score().View() == ComposeView::Score);
    form.SetText(tools_.selection, SelectionText());
}

std::wstring EditorComposeTab::SelectionText() const
{
    // The dragged beat range and how many notes it holds (a long note counts once); nothing without one.
    const auto &range = state_->NoteSelectionRange();
    if (!range)
        return {};
    const auto &document = state_->Document();
    std::size_t notes = 0;
    for (const auto id : state_->SelectedNoteIds())
        if (const auto note = document.FindNote(id); note && note->head.note.sourceOrder == id)
            ++notes;
    const auto label = [](const MusicalPosition p) {
        return std::format(L"{} · {}", p.measure + 1, utf8::ToWideLossy(Fraction(p.fraction)));
    };
    return std::format(L"{} → {} · {} {}", label(range->first), label(range->second), notes,
                       texts_->Get("Editor.notesSuffix"));
}

void EditorComposeTab::ShowLineBreak()
{
    // --- starts a new score row at the cursor's measure; lit while that measure already starts one.
    const auto &looks = view_->Theme().Compose();
    bool lit{};
    if (auto refused = Assign(lit, state_->HasSystemBreakAtCursor()))
        return view_->FailBuild(std::move(*refused));
    FormOf().SetLook(tools_.lineBreak, lit ? looks.toggleOn : looks.toggle);
    FormOf().SetText(tools_.lineBreak, L"---  " + std::wstring(texts_->Get("Editor.lineBreak")));
}

void EditorComposeTab::ShowHeads()
{
    MusicalPosition cursor;
    if (auto refused = Assign(cursor, HeadPosition()))
        return view_->FailBuild(std::move(*refused));
    notesSpacing_.Show(*heads_);
    for (auto *channel : channels_)
        channel->ShowHead(*heads_, cursor);
    MusicalPosition grid;
    const auto nearest =
        NearestGridPosition(state_->Document().Timeline(), state_->TimeMilliseconds(), state_->Score().division);
    if (auto refused = Assign(grid, nearest))
        return view_->FailBuild(std::move(*refused));
    heads_->SetText(rulerPosition_, PositionLabel(grid));
}

std::variant<MusicalPosition, EditError> EditorComposeTab::HeadPosition() const
{
    return PositionNearTime(state_->Document().Timeline(), state_->TimeMilliseconds(), 1024);
}

void EditorComposeTab::DrawPanels()
{
    const auto &places = view_->Places();
    for (const Rect &panel : {places.tools, places.inspector})
    {
        Box(panel, PanelFill);
        // The edge toward the middle of the screen.
        Box({panel.x > 0 ? panel.x : panel.x + panel.width - 1, panel.y, 1, panel.height}, theme::RuleStrong);
    }
    if (!state_->Score().TimeAxisShown())
    {
        Box({places.inspector.x, places.inspector.y, places.inspector.width, 1}, theme::RuleStrong);
        return;
    }
    // The head column's backgrounds; its buttons and values are the heads form above them.
    const Rect &heads = places.heads;
    Box(heads, {1, 1, 1, .62F});
    Box({heads.x, places.ruler.y, heads.width, places.ruler.height}, ui_colors::Faded(ui_colors::theme::EditorStrip, .97F));
    Box({heads.x, places.strip.y - 1, heads.width, 1}, theme::Rule);
    Box({heads.x + heads.width - 1, places.graph.y, 1, places.graph.height}, theme::RuleStrong);
}

std::array<float, layout::EffectRows.size() - 1> EditorComposeTab::RowRuleYs(const layout::ComposePlaces &places) const
{
    // Between two rows only (EDIT-01.23): at the top of each row but the first, in the workspace's row order.
    std::array<float, layout::EffectRows.size() - 1> ys{};
    for (std::size_t index = 1; index < layout::EffectRows.size(); ++index)
        ys[index - 1] = places.EffectHead(state_->RowOrder(), index).y;
    return ys;
}

void EditorComposeTab::DrawRowRules()
{
    const auto &looks = view_->Theme().Compose();
    const Rect &graph = view_->Places().graph;
    for (const float y : RowRuleYs(view_->Places()))
        Box({graph.x, y - looks.rowRuleWidth * .5F, graph.width, looks.rowRuleWidth}, looks.rowRule);
}

void EditorComposeTab::DrawToolStrip()
{
    state_->Mode().DrawTools(*view_, *state_, *texts_);
}

void EditorComposeTab::Advance(const double deltaSeconds)
{
    // Only Preview makes the play again; Realtime and Score edit without it.
    if (!state_->Score().PlayShown() || !preview_.Visible())
        return;
    preview_.Play().SetLive(view_->PreviewLive());
    ShowPreviewLive();
    const auto header = state_->Document().Header();
    const auto &look = view_->GetPlayLook();
    const EditorPreviewLook previewLook{view_->Areas().background,
                                        view_->BackgroundWritten(),
                                        {static_cast<float>(header.BackgroundOffsetX()),
                                         static_cast<float>(header.BackgroundOffsetY())},
                                        look.backgroundBrightness,
                                        look.keyBeamOpacity};
    preview_.Update(*state_, state_->Mode().Id(), previewLook, state_->Playing(), deltaSeconds);
}

void EditorComposeTab::ShowPreviewLive()
{
    const bool live = view_->PreviewLive();
    if (shownLive_ == live)
        return;
    shownLive_ = live;
    const auto &looks = view_->Theme().Compose();
    FormOf().SetLook(tools_.previewLive, live ? looks.toggleOn : looks.toggle);
    FormOf().SetText(tools_.previewLive, std::wstring(texts_->Get("Editor.previewLive")));
}

void EditorComposeTab::UpdateKeys(const InputState &input)
{
    if (state_->Score().ToolsOn())
        state_->Mode().HandleToolKeys(*state_, input);
}

void EditorComposeTab::UpdateTypingKeys(const InputState &input)
{
    if (input.WasKeyPressed(VK_UP))
        inspector_->StepTyped(1);
    if (input.WasKeyPressed(VK_DOWN))
        inspector_->StepTyped(-1);
}

void EditorComposeTab::Wheel(int direction, std::optional<Point> point, bool control)
{
    // Over the list the wheel scrolls it; Ctrl over the realtime ruler and lane steps the Beat division by one (up =
    // finer). On the score's strip it scrolls the score a row; Ctrl over the score zooms it at the pointer. Elsewhere
    // it steps the cursor a grid division.
    const Rect &list = view_->Places().list;
    const bool score = state_->Score().View() == ComposeView::Score;
    const auto scroll = score ? state_->Mode().ScoreScroll() : std::nullopt;
    const bool onScore = score && point && view_->Places().score.Contains(*point);
    if (scroll && point && view_->Places().scoreStrip.Contains(*point))
        state_->Mode().ScrollScoreView(*state_, scroll->offset + scroll->row * direction);
    else if (control && onScore)
        state_->Mode().ZoomScoreView(*state_, -direction, point);
    else if (point && list.Contains(*point))
    {
        const std::size_t size = Row().ListSize();
        state_->ScrollList(direction, size - std::min(size, layout::VisibleListRows(list.height)));
    }
    else if (control && OverLane(point))
        StepDivision(-direction);
    else
        state_->ReportRefusal(state_->Mode().ScrollScore(*state_, direction));
}

bool EditorComposeTab::UpdatePointer(const InputState &input, Point point)
{
    // Preview's tools are off: the chart neither follows the pointer nor takes a range or an erase.
    const bool tools = state_->Score().ToolsOn();
    if (tools)
        state_->Mode().TrackPointer(*state_, point);
    if (UpdateRowDrag(input, point))
        return true;
    if (UpdateSplit(input, point))
        return true;
    if (UpdateRowMenu(input, point))
        return true;
    if (UpdateScoreView(input, point))
        return true;
    if (!tools)
        return false;
    if (state_->Mode().UpdateScoreSelection(*state_, point, !input.IsMouseButtonDown(MouseButton::Left)))
        return true;
    // A right press erases; the refused erase was this press, and nothing else takes it.
    const bool pressed = input.WasMouseButtonPressed(MouseButton::Right);
    return pressed && state_->ReportRefusal(state_->Mode().EditScore(*state_, point, true));
}

void EditorComposeTab::Press(const InputState &input, Point point, bool doubleClick)
{
    // Preview's tools are off: a press on its lane edits nothing.
    if (!state_->Score().ToolsOn())
        return;
    // A press on the edit area or the score gives the Inspector, and Copy, Paste and Delete, back to the notes.
    const auto &places = view_->Places();
    const Rect &chart = state_->Score().TimeAxisShown() ? places.centre : places.score;
    if (state_->Focus() != EditorFocus::Notes && chart.Contains(point))
        state_->ClosePanel();
    // Ctrl+click picks notes one by one, as in Explorer; it neither edits nor starts a range. A note tool places.
    const bool control = input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    if (control && state_->Mode().ToggleScoreNote(*state_, point))
        return;
    if (!state_->Mode().BeginScoreSelection(*state_, point))
        if (state_->ReportRefusal(state_->Mode().EditScore(*state_, point, false)))
            return;
    if (doubleClick)
        state_->ReportRefusal(state_->Mode().ActivateScore(*state_, point));
}

OverlayId EditorComposeTab::OpenMenuBelow(const EditorForm::Id anchorId, const Rect at,
                                          const std::vector<PopupMenuItem> &items)
{
    EditorForm &form = FormOf();
    form.Place(anchorId, at);
    Visual2DNode *anchor = form.Node(anchorId);
    if (anchor == nullptr)
        return 0;
    const float scale = view_->FrameLayout().scale;
    PopupMenuStyle style = view_->Theme().Editor().menu;
    style.list = style.list.Scaled(scale);
    style.width *= scale;
    // Below the place's left end (Canvas coordinates, Y up).
    const Rect bounds = anchor->BoundsInCanvas();
    return OpenPopupMenu(view_->Overlays(), *anchor, {bounds.x, bounds.y}, items, style);
}

IEditorTab::Answer EditorComposeTab::Handle(const Action &action, const EditorActionContext &context)
{
    // The row menu reports from its anchor: Up, Down or Reset move its row; a dismissal only closes it.
    const Visual2DNode *rowAnchor = FormOf().Node(tools_.rowMenuAnchor);
    if (rowAnchor != nullptr && action.source == rowAnchor->Id())
    {
        const std::optional<RowMenu> menu = std::exchange(rowMenu_, std::nullopt);
        if (const auto chosen = action.SelectedIndex(); chosen.has_value() && menu.has_value())
            ChooseRowMenuItem(menu->row, *chosen);
        return {true, {}};
    }
    if (auto answer = EditorFormTab::Handle(action, context); answer.handled)
        return answer;
    for (auto *form : {&heads_, &inspector_})
    {
        if (!form->has_value())
            continue;
        if (auto answer = (*form)->Handle(action, context); answer.handled)
            return {true, std::move(answer.refused)};
    }
    return {};
}

std::optional<EditorMessage> EditorComposeTab::UpdateFields(const EditorActionContext &context)
{
    auto refused = EditorFormTab::UpdateFields(context);
    auto inspected = inspector_.has_value() ? inspector_->Update(context) : std::nullopt;
    return refused ? refused : inspected;
}

bool EditorComposeTab::Editing() const
{
    return EditorFormTab::Editing() || (inspector_.has_value() && inspector_->Editing());
}

std::optional<EditorAction> EditorComposeTab::ActionAt(const Point point) const
{
    const bool realtime = state_->Score().TimeAxisShown();
    if (auto action = state_->Score().ToolsOn() ? toolStrip_.ActionAt(point) : std::nullopt)
        return action;
    if (auto action = realtime ? list_.ActionAt(point) : std::nullopt)
        return action;
    if (auto action = state_->Score().View() == ComposeView::Realtime ? edit_.ActionAt(point) : std::nullopt)
        return action;
    return chart_.ActionAt(point);
}

Rect EditorComposeTab::StripRail() const
{
    const Rect &strip = view_->Places().scoreStrip;
    return {strip.x, strip.y, strip.width, std::max(0.0F, strip.height - layout::ScoreStripWidth * 2)};
}

Rect EditorComposeTab::StripThumb(const EditorScoreScroll &scroll, const Rect rail, const ScrollbarStyle &style)
{
    // As the engine's scrollbar: the share of the content in view, never shorter than its minimum, centred bar.
    const double shown = scroll.content > 0 ? std::min(1.0, scroll.view / scroll.content) : 1.0;
    const float length = std::max(std::min(style.minimumThumbLength, rail.height), rail.height * static_cast<float>(shown));
    const double hidden = scroll.content - scroll.view;
    const double share = hidden > 0 ? std::clamp(scroll.offset / hidden, 0.0, 1.0) : 0.0;
    const float bar = rail.width * style.barRatio;
    return {rail.x + (rail.width - bar) * .5F, rail.y + (rail.height - length) * static_cast<float>(share), bar, length};
}

void EditorComposeTab::DrawStrip()
{
    drawnThumb_ = thumb_;
    strip_.Begin();
    const auto scroll = state_->Mode().ScoreScroll();
    const auto &style = view_->Theme().Scrollbar(ScrollAxis::Vertical).style;
    const Rect rail = StripRail();
    if (scroll && rail.height > 0)
    {
        const Rect thumb = StripThumb(*scroll, rail, style);
        strip_.Box({thumb.x, rail.y, thumb.width, rail.height}, style.rail);
        ControlState look = thumb_.hovered ? ControlState::Hovered : ControlState::Normal;
        if (thumb_.held)
            look = ControlState::Pressed;
        strip_.Box(thumb, style.thumb.ColorFor(look));
        // The cursor's row on the rail.
        const double at = scroll->content > 0 ? std::clamp(scroll->current / scroll->content, 0.0, 1.0) : 0.0;
        const float y = rail.y + rail.height * static_cast<float>(at);
        strip_.Box({rail.x + StripNowInset, y - StripNowHeight * .5F, rail.width - StripNowInset * 2, StripNowHeight},
                   theme::Sun);
    }
    strip_.End();
}

void EditorComposeTab::ShowZoom()
{
    const auto scroll = state_->Mode().ScoreScroll();
    FormOf().SetEnabled(tools_.zoomIn, scroll && scroll->zoomIn);
    FormOf().SetEnabled(tools_.zoomOut, scroll && scroll->zoomOut);
}

bool EditorComposeTab::UpdateScoreView(const InputState &input, const Point point)
{
    const bool score = state_->Score().View() == ComposeView::Score;
    const auto scroll = score ? state_->Mode().ScoreScroll() : std::nullopt;
    const auto &style = view_->Theme().Scrollbar(ScrollAxis::Vertical).style;
    const Rect rail = StripRail();
    const auto thumbAt = [&](const EditorScoreScroll &shown) {
        const Rect thumb = StripThumb(shown, rail, style);
        return Rect{rail.x, thumb.y, rail.width, thumb.height};
    };
    // The thumb under the pointer at grab: the view's top that puts it there.
    const auto dragTo = [&](const float grab) {
        const Rect thumb = thumbAt(*scroll);
        const float travel = rail.height - thumb.height;
        const double share = travel > 0 ? std::clamp((point.y - grab - rail.y) / travel, 0.0F, 1.0F) : 0.0;
        state_->Mode().ScrollScoreView(*state_, share * std::max(0.0, scroll->content - scroll->view));
    };
    const ThumbState before = thumb_;
    thumb_.hovered = scroll.has_value() && thumbAt(*scroll).Contains(point);
    thumb_.held = false;
    bool used = false;
    if (scoreDrag_)
    {
        ScoreDrag &drag = *scoreDrag_;
        if (drag.rail && scroll)
            dragTo(drag.grab);
        if (!drag.rail)
        {
            drag.moved |= std::hypot(point.x - drag.start.x, point.y - drag.start.y) >= layout::DragThreshold;
            if (drag.moved)
                state_->Mode().PanScoreView(*state_, {point.x - drag.last.x, point.y - drag.last.y});
            drag.last = point;
        }
        thumb_.held = drag.rail;
        if (!input.IsMouseButtonDown(MouseButton::Left))
        {
            scoreDrag_.reset();
            thumb_.held = false;
        }
        used = true;
    }
    else if (scroll && input.WasMouseButtonPressed(MouseButton::Left))
    {
        const bool alt = input.IsKeyDown(VK_LMENU) || input.IsKeyDown(VK_RMENU);
        if (alt && view_->Places().score.Contains(point))
        {
            scoreDrag_ = ScoreDrag{false, point, point};
            used = true;
        }
        else if (rail.Contains(point))
        {
            // On the thumb the grab point stays under the pointer; elsewhere on the rail the thumb's middle comes to it.
            const Rect thumb = thumbAt(*scroll);
            const float grab = thumb.Contains(point) ? point.y - thumb.y : thumb.height * .5F;
            scoreDrag_ = ScoreDrag{true, point, point, grab};
            thumb_.held = true;
            dragTo(grab);
            used = true;
        }
    }
    if (thumb_ != before)
        state_->RequestRedraw();
    return used;
}

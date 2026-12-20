#include "EditorView.h"
#include "App/AssetPaths.h"
#include "Catalog/SongLayout.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiKit.h"
#include "Presentation/UiTheme.h"
#include "Tabs/EditorAudioTab.h"
#include "Tabs/EditorComposeTab.h"
#include "Tabs/EditorMetadataTab.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <format>
#include <iterator>
#include <cwctype>
#include <sstream>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;

EditorView::EditorView(ScreenVisual2DManager &manager, EditorWorkspace &state, TextCatalog &texts,
                       const SkinSetSelection &skin, const UiTheme &theme, ChartLoadWorkers &workers)
    : visuals(manager), workers_(workers), state_(state), texts_(texts), skin_(skin), theme_(theme),
      shell_(theme), fields_(theme), base_(skin, theme.Fonts(), state.DisplayValues()), dialog_(skin, theme.Fonts(), state.DisplayValues()), target_(base_)
{
    tabs_[static_cast<std::size_t>(EditorTab::Compose)] =
        std::make_unique<EditorComposeTab>(*this, state, texts, manager);
    tabs_[static_cast<std::size_t>(EditorTab::Audio)] = std::make_unique<EditorAudioTab>(*this, state, texts, manager);
    tabs_[static_cast<std::size_t>(EditorTab::Metadata)] = std::make_unique<EditorMetadataTab>(*this, state, texts);
}

// tabs_ is declared before the Canvas (its nodes call back into the tabs), so a view destroyed without Shutdown (an
// early exit, a test whose Check throws) still ends every borrow before the Canvas goes. Shutdown is safe twice.
EditorView::~EditorView()
{
    Shutdown();
}

IEditorTab &EditorView::CurrentTab() const noexcept
{
    return *tabs_[static_cast<std::size_t>(state_->Tab())];
}

void EditorView::Initialize(const EngineServices &services)
{
    window_.Borrow(services.window);
    rendering_ = Borrowed<Visual2DRenderSystem>(services.visual2DRendering);
    canvas = visuals->CreateOwnedCanvas({{layout::BaseWidth, layout::Height}, CanvasScaleMode::FixedHeight});
    static_cast<void>(canvas.SetVisible(true));
    node = canvas.Get()->CreateNode(Anchor::Center, "Editor");
    // The editor draws on a surface above the sliders, whose own track and thumb it replaces;
    // the sliders still take the pointer through it. Spectrum tiles sit above the surface.
    auto &surface = node->CreateChild("Editor.Surface");
    surface.SetZIndex(1);
    base_.Attach(*visuals, surface);
    // While Curves or Find is open the scrim stands above the shell and the tabs' controls and takes every press
    // under it; the dialog draws on its own surface above the scrim and its fields stand above that.
    dialogScrim_ = CreatePanel(*node, {}, "Editor.DialogScrim");
    dialogScrim_->AddComponent<RectangleCollider2DComponent>();
    dialogScrim_->AddComponent<PointerReceiverComponent>();
    dialogScrim_->SetZIndex(DialogScrimZ);
    dialogScrim_->SetVisible(false);
    auto &dialogSurface = node->CreateChild("Editor.DialogSurface");
    dialogSurface.SetZIndex(DialogSurfaceZ);
    dialog_.Attach(*visuals, dialogSurface);
    // The beat division slider stands where the Compose tab's tool row places it, above the surface.
    divisionSliderNode_ = ui_kit::Slider(theme_->Editor().division, *node, {}, {1, MaximumSliderDivision, 1},
                                          static_cast<float>(std::min(state_->Score().division, MaximumSliderDivision)),
                                          0, "Beat division");
    divisionSliderNode_->SetZIndex(DivisionSliderZ);
    for (auto &tab : tabs_)
        tab->Initialize(*node);
    std::array<std::string_view, EditorTabCount> tabKeys{};
    for (std::size_t index = 0; index < tabs_.size(); ++index)
        tabKeys[index] = tabs_[index]->CaptionKey();
    shell_.Initialize(*canvas.Get(), *node, *texts_, tabKeys, ShellCommands());
    alert_.emplace(*canvas.Get(), *skin_, *theme_, visuals.Get());
    list_.emplace(*canvas.Get(), *skin_, *theme_, "Editor.List", visuals.Get());
    fieldsNode_ = node->CreateChild("Editor.Fields");
    fieldsNode_->SetZIndex(FieldsZ);
    textInput_ = Borrowed<ITextInputHost>(services.textInput);
    windowControl_ = Borrowed<IWindowControl>(services.windowControl);
    fields_.Initialize(*fieldsNode_, services.textInput);
    ReloadSize();
    Build();
}

void EditorView::Shutdown() noexcept
{
    window_.Release();
    rendering_.Reset();
    if (canvas.Get())
    {
        keyboard_.Reset();
        pointer_.Reset(*canvas.Get());
    }
    alert_.reset();
    list_.reset();
    applyList_ = nullptr;
    shell_.Shutdown();
    fields_.Shutdown();
    fieldsNode_.Reset();
    fieldRects_.clear();
    for (auto &tab : tabs_)
        tab->Shutdown();
    // The surfaces' visuals and the view's nodes are on the Canvas: their borrows end before the Canvas destroys them.
    base_.Detach();
    dialog_.Detach();
    node.Reset();
    divisionSliderNode_.Reset();
    dialogScrim_.Reset();
    canvas.Reset();
    // With the Canvas gone nothing draws the icons any more.
    iconImages_.clear();
    divisionRect_.reset();
}

void EditorView::Advance(const double deltaSeconds)
{
    if (node)
        CurrentTab().Advance(deltaSeconds);
}

Rect EditorView::ToNode(Rect r) const noexcept
{
    return {r.x - frame_.width * .5F, layout::Height * .5F - r.y - r.height, r.width, r.height};
}

void EditorView::PlaceNode(Visual2DNode &target, Rect r) const
{
    target.SetBounds(ToNode(r));
}

void EditorView::PlaceCompose() noexcept
{
    const bool realtime = state_->Score().View() == ComposeView::Realtime;
    const float split = static_cast<float>(SplitHeight());
    places_ = realtime ? layout::RealtimePlaces(frame_.width, split) : layout::ScorePlaces(frame_.width);
}

void EditorView::RequestPointerShape(const PointerShape shape) const noexcept
{
    if (windowControl_)
        windowControl_->RequestPointerShape(shape);
}

void EditorView::SetSplitHeight(const int height) noexcept
{
    const int shown = SplitHeight();
    splitHeight_ = FitEditorSplitHeight(height);
    draggedSplit_.reset();
    if (SplitHeight() == shown)
        return;
    PlaceCompose();
    state_->RequestRebuild();
}

void EditorView::DragSplit(const std::optional<int> height) noexcept
{
    const int shown = SplitHeight();
    draggedSplit_ = height.has_value() ? std::optional{FitEditorSplitHeight(*height)} : std::nullopt;
    if (SplitHeight() == shown)
        return;
    PlaceCompose();
    state_->RequestRebuild();
}

void EditorView::ResetLayout()
{
    SetSplitHeight(DefaultEditorSplitHeight);
    state_->SetRowOrder(EditorRowOrder{});
}

std::optional<Point> EditorView::DesignPoint(const InputState &input) const
{
    const auto mapped =
        MapScreenPointer({static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
                         window_.Pixels(), *canvas.Get());
    if (!mapped)
        return std::nullopt;
    return Point{mapped->x / frame_.scale + frame_.width * .5F, layout::Height * .5F - mapped->y / frame_.scale};
}

void EditorView::ReloadSize()
{
    frame_ = layout::CalculateFrame(canvas.Get()->LogicalSize().width);
    node->Transform().SetScale(frame_.scale, frame_.scale, 1);
    const float pixelScale = std::max(.001F, canvas.Get()->PixelScale() * frame_.scale);
    for (EditorSurface *surface : {&base_, &dialog_})
        surface->SetSpace({frame_.width, layout::Height}, pixelScale);
    PlaceCompose();
    shell_.Resize(frame_.width, frame_.scale);
    for (auto &tab : tabs_)
        tab->Resize();
    pointer_.InvalidateHitTest();
    state_->RequestRebuild();
}

void EditorView::DrawLetterbox()
{
    // Bands cover the canvas outside the frame; their node units grow as the frame shrinks.
    const auto size = canvas.Get()->LogicalSize();
    const float halfWidth = size.width * .5F / frame_.scale, halfHeight = size.height * .5F / frame_.scale;
    const float frameHalf = frame_.width * .5F, frameTop = layout::Height * .5F;
    const auto band = [this](Rect r) {
        if (r.width > .01F && r.height > .01F)
            base_.Band(r, ui_colors::theme::Letterbox);
    };
    band({-halfWidth, frameTop, halfWidth * 2, halfHeight - frameTop});
    band({-halfWidth, -halfHeight, halfWidth * 2, halfHeight - frameTop});
    band({-halfWidth, -frameTop, halfWidth - frameHalf, frameTop * 2});
    band({frameHalf, -frameTop, halfWidth - frameHalf, frameTop * 2});
}

ImageHandle EditorView::IconImage(const std::wstring_view name)
{
    // An icon the skin cannot give leaves an empty handle: the button then shows no icon.
    auto path = Common(*skin_, L"Icons." + std::wstring(name));
    auto found = iconImages_.find(path);
    if (found == iconImages_.end())
    {
        auto lease = LeaseSkinImage(*visuals, *skin_, path);
        found = iconImages_.emplace(std::move(path), std::move(lease)).first;
    }
    return found->second.Get();
}

Visual2DOverlayLayer &EditorView::Overlays()
{
    return canvas.Get()->Overlays();
}

EditorTextSet EditorView::Texts() const noexcept
{
    return Editor(*texts_);
}

void EditorView::Button(Rect r, std::wstring text, EditorAction action, bool selected)
{
    DrawButton(r, std::move(text), selected);
    Control(r, std::move(action));
}

void EditorView::DrawButton(Rect r, std::wstring text, bool selected)
{
    // The dialogs' buttons: flat, cobalt when selected.
    Box(r, selected ? ui_colors::theme::Brand : White);
    if (!selected)
    {
        Box({r.x, r.y, r.width, 1}, ui_colors::theme::RuleStrong);
        Box({r.x, r.y + r.height - 1, r.width, 1}, ui_colors::theme::RuleStrong);
        Box({r.x, r.y, 1, r.height}, ui_colors::theme::RuleStrong);
        Box({r.x + r.width - 1, r.y, 1, r.height}, ui_colors::theme::RuleStrong);
    }
    // Long captions shrink to fit their button.
    float size = 13;
    while (size > 9 && EstimateTextWidth(text, size) > r.width - 10)
        --size;
    Label({r.x + 4, r.y, r.width - 8, r.height}, std::move(text),
          {size, selected ? White : ui_colors::theme::BrandText, TextAlignment::Center, 700});
}

void EditorView::FlatButton(Rect r, std::wstring text, EditorAction action, bool primary)
{
    Button(r, std::move(text), std::move(action), primary);
}

void EditorView::DrawSwitch(Rect row, std::wstring caption, bool on, EditorAction toggle)
{
    Label({row.x, row.y, row.width - 56, row.height}, std::move(caption), {14, theme::Ink, TextAlignment::Leading, 600});
    const Rect track{row.x + row.width - 44, row.y + (row.height - 24) * .5F, 44, 24};
    Box(track, on ? theme::Brand : ui_colors::Rgb(0x0F2A47, .2F), 12);
    Box({on ? track.x + 22 : track.x + 2, track.y + 2, 20, 20}, White, 10);
    Control(row, std::move(toggle));
}

void EditorView::InputField(Rect r, std::wstring label, std::wstring text, EditorTextFields::Commit commit, bool number,
                            bool showLabel, EditorTextFields::Typing typing)
{
    if (showLabel && !label.empty())
        Label({r.x, r.y - 18, r.width, 16}, label, {12, ui_colors::theme::Caption, TextAlignment::Leading, 600});
    Box(r, {1, 1, 1, .74F});
    Box({r.x, r.y + r.height - 2, r.width, 2}, ui_colors::Rgb(0xB5CFF5));
    if (fields_.Available() && !fieldsCovered_)
    {
        // The text field covers the box, so a press anywhere in it takes the keyboard; its text sits inset.
        fieldKey_.clear();
        std::format_to(std::back_inserter(fieldKey_), "{}@{:.0f},{:.0f}", utf8::ToUtf8Lossy(label), r.x, r.y);
        fields_.Declare(fieldKey_, ToNode(r), text, std::move(commit), number, std::move(typing));
        fieldRects_.push_back(r);
        return;
    }
    Label({r.x + 8, r.y, r.width - 16, r.height}, text, {15, ui_colors::theme::Ink, TextAlignment::Leading, 600, number});
    if (fieldsCovered_)
        return;
    Control(r, [label, text, commit](const EditorActionContext &context) {
        auto dialog = EditText(label, utf8::ToUtf8Lossy(text), context.view.Texts());
        // A click's action is the last step of its Update, so a dialog Windows cannot open or a rejection goes to
        // the status line.
        if (auto *const failed = std::get_if<EditorMessage>(&dialog))
        {
            context.state.SetStatus(std::move(*failed));
            return;
        }
        if (const auto &edited = std::get<std::optional<std::string>>(dialog))
        {
            if (auto rejected = commit(context, *edited))
            {
                context.state.SetStatus(std::move(*rejected));
                return;
            }
            context.state.RequestRebuild();
        }
    });
}

EditorModeAreas EditorView::Areas() const noexcept
{
    EditorModeAreas areas;
    areas.tools = places_.tools;
    areas.lane = places_.lane;
    areas.laneNotes = places_.LaneNotes();
    areas.judgeX = layout::HeadWidth + layout::JudgeOffset;
    areas.score = places_.score;
    areas.body = {0, layout::BodyTop, frame_.width, layout::BodyHeight};
    areas.background = buildBackground_;
    areas.musicMetadata = buildMusicMetadata_;
    const Rect &panel = places_.inspector;
    constexpr float Pad = layout::SidePadding;
    if (!state_->InspectedRow())
        areas.inspector = Rect{panel.x + Pad, panel.y + Pad, panel.width - Pad * 2, panel.height - Pad * 2};
    return areas;
}

void EditorView::BeginBuild()
{
    divisionRect_.reset();
    fieldRects_.clear();
    fields_.Begin();
    base_.Begin();
    dialog_.Begin();
}

void EditorView::SyncDialogScrim()
{
    const bool open = DialogOpen();
    dialogScrim_->GetComponent<SpriteVisualComponent>()->SetTint(theme_->Editor().cover);
    if (dialogScrim_->IsVisible() != open)
    {
        dialogScrim_->SetVisible(open);
        // The dialog's fields stand above the scrim while it is open, beside the surface otherwise.
        fieldsNode_->SetZIndex(open ? DialogFieldsZ : FieldsZ);
        pointer_.InvalidateHitTest();
    }
    // Over the whole Canvas, letterbox bands included (node units grow as the frame shrinks).
    const auto size = canvas.Get()->LogicalSize();
    const float halfWidth = size.width * .5F / frame_.scale, halfHeight = size.height * .5F / frame_.scale;
    dialogScrim_->SetBounds({-halfWidth, -halfHeight, halfWidth * 2, halfHeight * 2});
}

void EditorView::EndBuild()
{
    DrawLetterbox();
    fields_.End();
    base_.End();
    dialog_.End();
    textRevision_ = texts_->Revision();
    state_->FinishBuild();
}

void EditorView::FindChartFiles()
{
    // The chart's BG for Preview and the Metadata thumbnail, from the song folder's BG folder.
    std::error_code error;
    auto path =
        SongLayout::BackgroundPath(state_->Request().SongFolder(), state_->Document().Header().BackgroundFile());
    const bool found = path && std::filesystem::is_regular_file(*path, error);
    buildBackground_ = found ? std::move(path) : std::nullopt;
    buildMusicMetadata_ = state_->MusicMetadataPath();
}

void EditorView::BuildContent()
{
    FindChartFiles();
    PlaceCompose();
    const auto current = static_cast<std::size_t>(state_->Tab());
    for (std::size_t index = 0; index < tabs_.size(); ++index)
        tabs_[index]->Show(index == current);
    BeginBuild();
    // Native editors would sit above a modal, so fields beneath one are drawn only.
    fieldsCovered_ = curves_.has_value() || findOpen_ || alert_->IsOpen();
    Box({0, 0, frame_.width, layout::Height}, ui_colors::theme::Surface);
    CurrentTab().Build();
    // A failed draw or chart query (FailBuild) ends the build here.
    if (buildFailure_)
        return;
    // Before the footer, so a curve failure the tab just drew shows in this build's status line.
    state_->ReportAutomationError();
    SyncInputControls();
    fieldsCovered_ = alert_->IsOpen();
    DrawInto(dialog_, [this] {
        DrawCurvesDialog();
        DrawFindDialog();
    });
    SyncDialogScrim();
    EndBuild();
}

void EditorView::Build()
{
    buildFailure_.reset();
    // A chart or mode query that cannot compile the chart, or a failed draw, calls FailBuild with its reason.
    BuildContent();
    buildFailed_ = buildFailure_.has_value();
    if (buildFailure_)
    {
        // Drop partial packets and their callbacks. Keep navigation and time
        // correction available, with no automatic retry until the next action.
        state_->SetStatus(std::move(*buildFailure_));
        for (auto &tab : tabs_)
            tab->BuildFailed();
        BeginBuild();
        ReleaseControls();
        divisionSliderNode_->SetVisible(false);
        pointer_.InvalidateHitTest();
        Box({0, 0, frame_.width, layout::Height}, ui_colors::theme::Surface);
        Label({24, layout::BodyTop + 16, frame_.width - 48, 24}, state_->Status().Show(*texts_),
              {14, ui_colors::theme::Danger, TextAlignment::Leading, 700});
        SyncInputControls();
        EndBuild();
    }
    // The shell shows what this build's state changed (its parts compare their own numbers).
    shell_.Refresh(*state_);
}

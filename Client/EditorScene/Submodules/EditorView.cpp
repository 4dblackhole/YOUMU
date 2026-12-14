#include "EditorView.h"
#include "App/AssetPaths.h"
#include "Catalog/SongLayout.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiKit.h"
#include "Presentation/UiTheme.h"
#include "Tabs/EditorAudioTab.h"
#include "Tabs/EditorComposeTab.h"
#include "Tabs/EditorMetadataTab.h"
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
                       const SkinSetSelection &skin, const UiTheme &theme)
    : visuals(manager), state_(state), texts_(texts), skin_(skin), theme_(theme),
      shell_(theme), fields_(theme), textContents_(theme.Fonts())
{
    tabs_[static_cast<std::size_t>(EditorTab::Compose)] = std::make_unique<EditorComposeTab>(*this, state, texts);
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
    canvas = visuals->CreateOwnedCanvas({{layout::BaseWidth, layout::Height}, CanvasScaleMode::FixedHeight});
    static_cast<void>(canvas.SetVisible(true));
    node = canvas.Get()->CreateNode(Anchor::Center, "Editor");
    // The editor draws on a surface above the sliders, whose own track and thumb it replaces;
    // the sliders still take the pointer through it. Spectrum tiles sit above the surface.
    auto &surface = node->CreateChild("Editor.Surface");
    surface.SetZIndex(1);
    stage_.Attach(surface.AddComponent<EditorVisual>());
    // While Curves or Find is open the scrim stands above the shell and the tabs' controls and takes every press
    // under it; the dialog draws on its own surface above the scrim and its fields stand above that.
    dialogScrim_ = CreatePanel(*node, {}, "Editor.DialogScrim");
    dialogScrim_->AddComponent<RectangleCollider2DComponent>();
    dialogScrim_->AddComponent<PointerReceiverComponent>();
    dialogScrim_->SetZIndex(DialogScrimZ);
    dialogScrim_->SetVisible(false);
    auto &dialogSurface = node->CreateChild("Editor.DialogSurface");
    dialogSurface.SetZIndex(DialogSurfaceZ);
    dialogVisual_ = Borrowed<EditorVisual>(dialogSurface.AddComponent<EditorVisual>());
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
    fields_.Initialize(*fieldsNode_, services.textInput);
    ReloadSize();
    Build();
}

void EditorView::Shutdown() noexcept
{
    window_.Release();
    stage_.Detach();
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
    textContents_.Clear();
    fieldRects_.clear();
    for (auto &tab : tabs_)
        tab->Shutdown();
    // The dialog's visual and the view's nodes are on the Canvas: their borrows end before the Canvas destroys them.
    dialogVisual_.Reset();
    node.Reset();
    divisionSliderNode_.Reset();
    dialogScrim_.Reset();
    canvas.Reset();
    // With the Canvas gone nothing draws the build images or the icons any more.
    buildImages_.clear();
    drawnImages_.clear();
    iconImages_.clear();
    divisionRect_.reset();
}

Rect EditorView::ToNode(Rect r) const noexcept
{
    return {r.x - frame_.width * .5F, layout::Height * .5F - r.y - r.height, r.width, r.height};
}

void EditorView::PlaceNode(Visual2DNode &target, Rect r) const
{
    target.SetBounds(ToNode(r));
}

float EditorView::ContentRight() const noexcept
{
    return layout::ContentRight(frame_.width, CurrentTab().HasInspector());
}

Rect EditorView::PanelBody() const noexcept
{
    const float left = frame_.width - layout::InspectorWidth;
    return {left + 20, layout::TrackTop + 48 + 12, layout::InspectorWidth - 40,
            layout::BodyBottom - layout::TrackTop - 48 - 12 - 16};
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
            stage_.Visual().AddRectangle(r, ui_colors::theme::Letterbox, 0);
    };
    band({-halfWidth, frameTop, halfWidth * 2, halfHeight - frameTop});
    band({-halfWidth, -halfHeight, halfWidth * 2, halfHeight - frameTop});
    band({-halfWidth, -frameTop, halfWidth - frameHalf, frameTop * 2});
    band({frameHalf, -frameTop, halfWidth - frameHalf, frameTop * 2});
}

void EditorView::Box(Rect r, Color color, float radius)
{
    Surface().AddRectangle(ToNode(r), color, radius);
}

float EditorView::PixelScale() const noexcept
{
    const auto *surface = canvas.Get();
    return surface ? std::max(.001F, surface->PixelScale() * frame_.scale) : 1;
}

void EditorView::Image(Rect r, const std::filesystem::path &path, Color tint)
{
    // A skin image that does not decode in a user skin shows the Default Skin's image of the same name; without
    // either the box stays empty (the game log names the file).
    const ImageHandle image = LeaseSkinForBuild(path);
    if (image)
        DrawImage(r, image, tint);
}

void EditorView::DrawImage(const Rect r, const ImageHandle image, const Color tint)
{
    DrawPacket packet{};
    packet.bounds = ToNode(r);
    packet.color = tint;
    packet.content = ImagePacket{image};
    Surface().AddPacket(std::move(packet));
}

void EditorView::ContainedImage(Rect r, const std::filesystem::path &image, Color tint)
{
    DrawContained(r, LeaseForBuild(image, {}), tint);
}

void EditorView::ContainedThumbnail(Rect r, const std::filesystem::path &image, Color tint)
{
    // Read just large enough for the box on screen; a larger window reads it again at the next size step.
    DrawContained(r, LeaseForBuild(image, ImageFitFor({r.width, r.height}, PixelScale())), tint);
}

const EditorView::BuildImage *EditorView::FindBuilt(const std::vector<BuildImage> &images,
                                                    const std::filesystem::path &path, const std::uint32_t step)
{
    const auto found =
        std::ranges::find_if(images, [&](const BuildImage &built) { return built.step == step && built.path == path; });
    return found == images.end() ? nullptr : &*found;
}

ImageHandle EditorView::LeaseForBuild(const std::filesystem::path &path, const ImageFit fit)
{
    const std::uint32_t step = ImageFitStep(fit);
    if (const BuildImage *const built = FindBuilt(buildImages_, path, step))
        return built->image.Get();
    // The previous build's lease of the same image ends only after this one is taken (EndBuild), so it stays loaded.
    buildImages_.push_back({path, step, visuals->LeaseImage(path, fit)});
    return buildImages_.back().image.Get();
}

ImageHandle EditorView::LeaseSkinForBuild(const std::filesystem::path &path)
{
    if (const BuildImage *const built = FindBuilt(buildImages_, path, 0))
        return built->image.Get();
    // A skin image the shown build could not load is not read (nor logged) again by every build after it.
    const BuildImage *const drawn = FindBuilt(drawnImages_, path, 0);
    ImageLease lease = drawn != nullptr && !drawn->image ? ImageLease{} : LeaseSkinImage(*visuals, *skin_, path);
    buildImages_.push_back({path, 0, std::move(lease)});
    return buildImages_.back().image.Get();
}

void EditorView::DrawContained(const Rect r, const ImageHandle handle, const Color tint)
{
    if (handle.value == 0)
        throw std::runtime_error("The chart background image could not be loaded.");
    DrawImage(ContainedImageBounds(r, visuals->GetImageSize(handle)), handle, tint);
}

void EditorView::Icon(Rect r, std::wstring_view name, Color tint)
{
    Image(r, Common(*skin_, L"Icons." + std::wstring(name)), tint);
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

void EditorView::Text(Rect r, std::wstring text, float size, Color color)
{
    DrawPacket p{};
    p.bounds = ToNode(r);
    p.color = color;
    p.content = TextPacket{textContents_.Get(text, {size, TextAlignment::Leading, 600, false})};
    Surface().AddPacket(std::move(p));
}

TextContentHandle EditorView::SharedText(std::wstring_view text, const EditorTextStyle &style)
{
    return textContents_.Get(text, {style.size, style.alignment, style.weight, style.number});
}

void EditorView::Label(Rect r, std::wstring text, EditorTextStyle style)
{
    // Captions are laid out from the top of their box; centre one line in the rectangle.
    const float line = style.size * 1.36F;
    DrawPacket p{};
    p.bounds = ToNode({r.x, r.y + (r.height - line) * .5F, r.width, line});
    p.color = style.color;
    p.content = TextPacket{SharedText(text, style)};
    Surface().AddPacket(std::move(p));
}

EditorTextSet EditorView::Texts() const noexcept
{
    return Editor(*texts_);
}

void EditorView::Control(Rect r, EditorAction action)
{
    stage_.Region(r, std::move(action));
}

void EditorView::Button(Rect r, std::wstring text, EditorAction action, bool selected)
{
    DrawButton(r, std::move(text), selected);
    Control(r, std::move(action));
}

void EditorView::Button(Rect r, std::wstring text, std::function<void()> action, bool selected)
{
    DrawButton(r, std::move(text), selected);
    Region(r, std::move(action));
}

void EditorView::Region(Rect r, std::function<void()> action)
{
    Control(r, [action = std::move(action)](const EditorActionContext &) { action(); });
}

void EditorView::TextField(Rect r, std::wstring label, std::wstring text, FieldCommit commit, bool number)
{
    InputField(r, std::move(label), std::move(text),
               [commit = std::move(commit)](const EditorActionContext &, const std::string &typed) { return commit(typed); },
               number);
}

void EditorView::DrawButton(Rect r, std::wstring text, bool selected)
{
    // Modes use this for their own buttons: flat, cobalt when selected.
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
        std::format_to(std::back_inserter(fieldKey_), "{}@{:.0f},{:.0f}", Utf8(label), r.x, r.y);
        fields_.Declare(fieldKey_, ToNode(r), text, std::move(commit), number, std::move(typing));
        fieldRects_.push_back(r);
        return;
    }
    Label({r.x + 8, r.y, r.width - 16, r.height}, text, {15, ui_colors::theme::Ink, TextAlignment::Leading, 600, number});
    if (fieldsCovered_)
        return;
    Control(r, [label, text, commit](const EditorActionContext &context) {
        if (auto edited = EditText(label, Utf8(text), context.view.Texts()))
        {
            // A click's action is the last step of its Update, so a rejection is shown as Update shows a throw.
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
    const float right = ContentRight();
    areas.lane = {layout::HeadWidth, layout::LaneTop, right - layout::HeadWidth, layout::LaneHeight};
    areas.laneNotes = {areas.lane.x, layout::LaneNotesTop, areas.lane.width, layout::LaneNotesHeight};
    areas.judgeX = layout::HeadWidth + layout::JudgeOffset;
    areas.score = {0, layout::TrackTop, right, layout::BodyBottom - layout::TrackTop};
    areas.body = {0, layout::BodyTop, frame_.width, layout::BodyHeight};
    areas.background = buildBackground_;
    areas.musicMetadata = buildMusicMetadata_;
    areas.tools.y = layout::BodyTop;
    if (state_->Panel() == EditorPanel::Notes)
        areas.inspector = PanelBody();
    return areas;
}

void EditorView::BeginBuild()
{
    buildImages_.clear();
    divisionRect_.reset();
    fieldRects_.clear();
    fields_.Begin();
    stage_.Begin();
    dialogVisual_->Clear();
}

EditorVisual &EditorView::Surface() noexcept
{
    return drawingDialog_ ? *dialogVisual_ : stage_.Visual();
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
    // The new packets replace the shown ones, so the images only the shown build drew are released now.
    drawnImages_ = std::move(buildImages_);
    buildImages_.clear();
    DrawLetterbox();
    fields_.End();
    stage_.Finish();
    dialogVisual_->Finish();
    textContents_.EndBuild();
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
    const auto current = static_cast<std::size_t>(state_->Tab());
    for (std::size_t index = 0; index < tabs_.size(); ++index)
        tabs_[index]->Show(index == current);
    BeginBuild();
    // Native editors would sit above a modal, so fields beneath one are drawn only.
    fieldsCovered_ = curves_.has_value() || findOpen_ || alert_->IsOpen();
    Box({0, 0, frame_.width, layout::Height}, ui_colors::theme::Surface);
    CurrentTab().Build();
    // Before the footer, so a curve failure the tab just drew shows in this build's status line.
    state_->ReportAutomationError();
    SyncInputControls();
    fieldsCovered_ = alert_->IsOpen();
    drawingDialog_ = true;
    DrawCurvesDialog();
    DrawFindDialog();
    drawingDialog_ = false;
    SyncDialogScrim();
    EndBuild();
}

void EditorView::Build()
{
    try
    {
        BuildContent();
        buildFailed_ = false;
    }
    catch (const std::exception &error)
    {
        // Drop partial packets and their callbacks. Keep navigation and time
        // correction available, with no automatic retry until the next action.
        state_->SetStatus(error.what());
        buildFailed_ = true;
        for (auto &tab : tabs_)
            tab->BuildFailed();
        BeginBuild();
        ReleaseControls();
        divisionSliderNode_->SetVisible(false);
        pointer_.InvalidateHitTest();
        Box({0, 0, frame_.width, layout::Height}, ui_colors::theme::Surface);
        Label({24, layout::BodyTop + 16, frame_.width - 48, 24}, Wide(state_->Status()),
              {14, ui_colors::theme::Danger, TextAlignment::Leading, 700});
        SyncInputControls();
        EndBuild();
    }
    // The shell shows what this build's state changed (its parts compare their own numbers).
    shell_.Refresh(*state_);
}

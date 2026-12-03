#include "EditorView.h"
#include "App/AssetPaths.h"
#include "Catalog/SongLayout.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/UiFonts.h"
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
                       const SkinSetSelection &skin, const UiFonts &fonts)
    : visuals(manager), state_(state), texts_(texts), skin_(skin), fonts_(fonts), alert_(skin, fonts),
      menuBar_(fonts), fields_(fonts), textContents_(fonts)
{
    tabs_[static_cast<std::size_t>(EditorTab::Compose)] = std::make_unique<EditorComposeTab>(*this, state, texts);
    tabs_[static_cast<std::size_t>(EditorTab::Audio)] = std::make_unique<EditorAudioTab>(*this, state, texts, manager);
    tabs_[static_cast<std::size_t>(EditorTab::Metadata)] = std::make_unique<EditorMetadataTab>(*this, state, texts);
}

EditorView::~EditorView() = default;

IEditorTab &EditorView::CurrentTab() const noexcept
{
    return *tabs_[static_cast<std::size_t>(state_.Tab())];
}

void EditorView::Initialize(const EngineServices &services)
{
    width = services.windowWidth;
    height = services.windowHeight;
    canvas = visuals.CreateOwnedCanvas({{layout::BaseWidth, layout::Height}, CanvasScaleMode::FixedHeight});
    static_cast<void>(canvas.SetVisible(true));
    node = &canvas.Get()->CreateNode(Anchor::Center, "Editor");
    // The editor draws on a surface above the sliders, whose own track and thumb it replaces;
    // the sliders still take the pointer through it. Spectrum tiles sit above the surface.
    auto &surface = node->CreateChild("Editor.Surface");
    surface.SetZIndex(1);
    visual = &surface.AddComponent<EditorVisual>();
    VisualStyle sliderStyle{};
    sliderStyle.normal.alpha = 0;
    sliderStyle.hovered.alpha = 0;
    sliderStyle.pressed.alpha = 0;
    sliderStyle.disabled.alpha = 0;
    // The sliders own dragging; the editor draws their tracks itself.
    divisionSliderNode_ = &CreateSlider(*node, {}, (state_.Score().division - 1) / 15.0F, "Beat division");
    divisionSliderNode_->GetComponent<SpriteVisualComponent>()->SetStyle(sliderStyle);
    timelineSliderNode_ = &CreateSlider(*node, {}, 0, "Editor timeline");
    timelineSliderNode_->GetComponent<SpriteVisualComponent>()->SetStyle(sliderStyle);
    for (auto &tab : tabs_)
        tab->Initialize(*node);
    menuBar_.Initialize(*node, texts_);
    alert_.Initialize(*canvas.Get(), &visuals);
    fields_.Initialize(services.windowControl);
    ReloadSize();
    Build();
}

void EditorView::Shutdown() noexcept
{
    controls.clear();
    if (canvas.Get())
    {
        sliderInput_.Reset(*canvas.Get());
        alertInput_.Reset(*canvas.Get());
    }
    alert_.Shutdown();
    menuBar_.Shutdown();
    fields_.Shutdown();
    textContents_.Clear();
    fieldRects_.clear();
    for (auto &tab : tabs_)
        tab->Shutdown();
    canvas.Reset();
    node = nullptr;
    divisionSliderNode_ = nullptr;
    timelineSliderNode_ = nullptr;
    divisionRect_.reset();
    visual = nullptr;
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
            layout::FooterTop - layout::TrackTop - 48 - 12 - 16};
}

std::optional<Point> EditorView::DesignPoint(const InputState &input) const
{
    const auto mapped =
        MapScreenPointer({static_cast<float>(input.MousePositionX()), static_cast<float>(input.MousePositionY())},
                         {static_cast<float>(width), static_cast<float>(height)}, *canvas.Get());
    if (!mapped)
        return std::nullopt;
    return Point{mapped->x / frame_.scale + frame_.width * .5F, layout::Height * .5F - mapped->y / frame_.scale};
}

void EditorView::ReloadSize()
{
    frame_ = layout::CalculateFrame(canvas.Get()->LogicalSize().width);
    node->Transform().SetScale(frame_.scale, frame_.scale, 1);
    menuBar_.Resize(frame_.width);
    for (auto &tab : tabs_)
        tab->Resize();
    sliderInput_.InvalidateHitTest();
    state_.RequestRebuild();
}

void EditorView::DrawLetterbox()
{
    // Bands cover the canvas outside the frame; their node units grow as the frame shrinks.
    const auto size = canvas.Get()->LogicalSize();
    const float halfWidth = size.width * .5F / frame_.scale, halfHeight = size.height * .5F / frame_.scale;
    const float frameHalf = frame_.width * .5F, frameTop = layout::Height * .5F;
    const auto band = [this](Rect r) {
        if (r.width > .01F && r.height > .01F)
            visual->AddRectangle(r, ui_colors::theme::Letterbox, 0);
    };
    band({-halfWidth, frameTop, halfWidth * 2, halfHeight - frameTop});
    band({-halfWidth, -halfHeight, halfWidth * 2, halfHeight - frameTop});
    band({-halfWidth, -frameTop, halfWidth - frameHalf, frameTop * 2});
    band({frameHalf, -frameTop, halfWidth - frameHalf, frameTop * 2});
}

void EditorView::Box(Rect r, Color color, float radius)
{
    visual->AddRectangle(ToNode(r), color, radius);
}

float EditorView::PixelScale() const noexcept
{
    const auto *surface = canvas.Get();
    return surface ? std::max(.001F, surface->PixelScale() * frame_.scale) : 1;
}

void EditorView::Image(Rect r, const std::filesystem::path &path, Color tint)
{
    DrawPacket packet{};
    packet.bounds = ToNode(r);
    const ImageHandle image = visuals.RegisterImage(path);
    if (image.value == 0)
        throw std::runtime_error("Editor skin image could not be loaded.");
    packet.color = tint;
    packet.content = ImagePacket{image};
    visual->AddPacket(std::move(packet));
}

void EditorView::ContainedImage(Rect r, const std::filesystem::path &image, Color tint)
{
    const auto handle = visuals.RegisterImage(image);
    if (handle.value == 0)
        throw std::runtime_error("The chart background image could not be loaded.");
    Image(ContainedImageBounds(r, visuals.GetImageSize(handle).value_or(Size{})), image, tint);
}

void EditorView::Icon(Rect r, std::wstring_view name, Color tint)
{
    Image(r, Common(skin_, L"Icons." + std::wstring(name)), tint);
}

void EditorView::Text(Rect r, std::wstring text, float size, Color color)
{
    DrawPacket p{};
    p.bounds = ToNode(r);
    p.color = color;
    p.content = TextPacket{textContents_.Get(text, {size, TextAlignment::Leading, 600, false})};
    visual->AddPacket(std::move(p));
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
    visual->AddPacket(std::move(p));
}

void EditorView::Slanted(Rect r, float leftLean, float rightLean, Color color)
{
    // One-pixel rows draw the leaning edge; the batch keeps them a single packet.
    const float step = 1.0F / std::max(1.0F, PixelScale());
    for (float y = 0; y < r.height; y += step)
    {
        const float depth = (y + step * .5F) / r.height;
        const float left = r.x + leftLean * (1 - depth);
        const float right = r.x + r.width - rightLean * depth;
        Box({left, r.y + y, std::max(0.0F, right - left), std::min(step, r.height - y) + .05F}, color);
    }
}

EditorTextSet EditorView::Texts() const noexcept
{
    return Editor(texts_);
}

void EditorView::Control(Rect r, EditorAction action)
{
    controls.push_back({r, std::move(action)});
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

void EditorView::Field(Rect r, std::wstring_view label, std::string &value)
{
    // The value is a draft in the workspace's forms, which outlive the field's commit.
    InputField(r, std::wstring(label), Wide(value),
               [&value](const EditorActionContext &context, const std::string &typed) -> std::optional<std::string> {
                   value = typed;
                   context.state.RequestRebuild();
                   return std::nullopt;
               },
               true);
}

TextInputBounds EditorView::ScreenBounds(Rect r) const noexcept
{
    // Frame -> canvas logical (centre origin) -> window pixels.
    const auto *surface = canvas.Get();
    const float pixel = surface ? surface->PixelScale() : 1;
    const auto size = surface ? surface->LogicalSize() : Size{layout::BaseWidth, layout::Height};
    const float left = (r.x - frame_.width * .5F) * frame_.scale + size.width * .5F;
    const float top = (r.y - layout::Height * .5F) * frame_.scale + size.height * .5F;
    return {static_cast<std::int32_t>(std::lround(left * pixel)), static_cast<std::int32_t>(std::lround(top * pixel)),
            static_cast<std::uint32_t>(std::max(1L, std::lround(r.width * frame_.scale * pixel))),
            static_cast<std::uint32_t>(std::max(1L, std::lround(r.height * frame_.scale * pixel)))};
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
        // The native editor sits inside the underline, inset from the box.
        const Rect inner{r.x + 6, r.y + 4, r.width - 12, r.height - 8};
        const auto font = static_cast<std::uint32_t>(std::max(1.0F, std::round(15 * PixelScale())));
        fieldKey_.clear();
        std::format_to(std::back_inserter(fieldKey_), "{}@{:.0f},{:.0f}", Utf8(label), r.x, r.y);
        fields_.Declare(fieldKey_, ScreenBounds(inner), font, text, std::move(commit), number, std::move(typing));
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
    areas.judgeX = layout::HeadWidth + layout::JudgeOffset;
    areas.score = {0, layout::TrackTop, right, layout::FooterTop - layout::TrackTop};
    areas.body = {0, layout::BodyTop, frame_.width, layout::BodyHeight};
    areas.background = buildBackground_;
    areas.musicMetadata = buildMusicMetadata_;
    areas.tools.y = layout::BodyTop;
    if (state_.Panel() == EditorPanel::Notes)
        areas.inspector = PanelBody();
    return areas;
}

void EditorView::BeginBuild()
{
    controls.clear();
    divisionRect_.reset();
    fieldRects_.clear();
    fields_.Begin();
    visual->Clear();
}

void EditorView::DrawShell()
{
    DrawTabs();
    SyncInputControls();
    DrawFooter();
}

void EditorView::EndBuild()
{
    DrawLetterbox();
    fields_.End();
    visual->Finish();
    textContents_.EndBuild();
    textRevision_ = texts_.Revision();
    state_.FinishBuild();
}

void EditorView::FindChartFiles()
{
    // The chart's BG for Preview and the Metadata thumbnail, from the song folder's BG folder.
    std::error_code error;
    auto path = SongLayout::BackgroundPath(state_.Request().SongFolder(), state_.Document().Header().BackgroundFile());
    const bool found = path && std::filesystem::is_regular_file(*path, error);
    buildBackground_ = found ? std::move(*path) : std::filesystem::path{};
    buildMusicMetadata_ = state_.MusicMetadataPath().value_or(std::filesystem::path{});
}

void EditorView::BuildContent()
{
    FindChartFiles();
    const auto current = static_cast<std::size_t>(state_.Tab());
    for (std::size_t index = 0; index < tabs_.size(); ++index)
        tabs_[index]->Show(index == current);
    BeginBuild();
    // Native editors would sit above a modal, so fields beneath one are drawn only.
    fieldsCovered_ = curves_.has_value() || findOpen_ || alert_.IsOpen();
    Box({0, 0, frame_.width, layout::Height}, ui_colors::theme::Surface);
    CurrentTab().Build();
    // Before the footer, so a curve failure the tab just drew shows in this build's status line.
    state_.ReportAutomationError();
    DrawShell();
    fieldsCovered_ = alert_.IsOpen();
    DrawCurvesDialog();
    DrawFindDialog();
    EndBuild();
}

void EditorView::Build()
{
    try
    {
        const auto &request = state_.Request();
        const auto header = state_.Document().Header();
        std::wstring mode = Wide(header.Mode());
        std::ranges::transform(mode, mode.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towupper(c)); });
        menuBar_.SetDocument({request.songTitle.empty() ? state_.Document().SourcePath().stem().wstring() : request.songTitle,
                              request.songArtist, Wide(header.Name()), std::move(mode), !state_.Creating()});
        menuBar_.Refresh(state_.Document().Dirty());
        BuildContent();
        buildFailed_ = false;
    }
    catch (const std::exception &error)
    {
        // Drop partial packets and their callbacks. Keep navigation and time
        // correction available, with no automatic retry until the next action.
        state_.SetStatus(error.what());
        buildFailed_ = true;
        for (auto &tab : tabs_)
            tab->BuildFailed();
        BeginBuild();
        sliderInput_.Reset(*canvas.Get());
        divisionSliderNode_->SetVisible(false);
        sliderInput_.InvalidateHitTest();
        Box({0, 0, frame_.width, layout::Height}, ui_colors::theme::Surface);
        Label({24, layout::BodyTop + 16, frame_.width - 48, 24}, Wide(state_.Status()),
              {14, ui_colors::theme::Danger, TextAlignment::Leading, 700});
        DrawShell();
        EndBuild();
    }
}

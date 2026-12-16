#include "EditorShell.h"
#include "EditorLayout.h"
#include "EditorNodes.h"
#include "EditorSupport.h"
#include "Presentation/UiKit.h"
#include "Texts/EditorScene/EditorTexts.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <cwctype>
#include <optional>
#include <utility>

using namespace PhantomCore;
namespace layout = editor_layout;

namespace
{
    constexpr std::int32_t ShellZ = 3;
} // namespace

EditorShell::EditorShell(const UiTheme &theme) noexcept
    : theme_(theme), menus_(theme), transport_(theme),
      watches_{{EditorRevisionWatch{EditorChange::Document, EditorChange::Layout},
                EditorRevisionWatch{EditorChange::Layout}, EditorRevisionWatch{EditorChange::Status},
                EditorRevisionWatch{EditorChange::Layout, EditorChange::Document}}}
{
}

void EditorShell::Initialize(Visual2DCanvas &canvas, Visual2DNode &frame, TextCatalog &texts,
                             const std::array<std::string_view, EditorTabCount> tabKeys, EditorShellCommands commands)
{
    texts_ = texts;
    tabKeys_ = tabKeys;
    frame_ = frame;
    menus_.Initialize(canvas, frame, texts);
    transport_.Initialize(frame, texts, std::move(commands.transport));
    const auto &looks = theme_->Editor();
    footerNode_ = CreatePanel(frame, {0, 0, layout::BaseWidth, layout::FooterHeight}, "Editor.Footer");
    footerNode_->SetZIndex(ShellZ);
    status_ = CreateLabel(*footerNode_, {}, L"", "Editor.Status");
    footer_.emplace(*theme_, *footerNode_);
    controls_.back = footer_->Button({}, L"", looks.back, std::move(commands.back));
    controls_.save = footer_->Button({}, L"", looks.save, std::move(commands.save));
    saved_ = EditorSavedBand::Create(frame, *theme_);
    Restyle();
    PlaceFooter();
}

void EditorShell::Restyle()
{
    const auto &looks = theme_->Editor();
    themeRevision_ = theme_->Revision();
    footerNode_->GetComponent<SpriteVisualComponent>()->SetTint(looks.footer);
    footer_->SetLook(controls_.back, looks.back);
    footer_->SetLook(controls_.save, looks.save);
    menus_.Restyle();
    transport_.Restyle();
    watches_.Forget();
}

void EditorShell::Shutdown() noexcept
{
    menus_.Shutdown();
    transport_.Shutdown();
    footer_.reset();
    // The footer's id is kept and every borrow into it ends before the frame removes it.
    const auto footer = footerNode_ ? std::optional<NodeId>{footerNode_->Id()} : std::nullopt;
    const auto saved = saved_ ? std::optional<NodeId>{saved_->Owner().Id()} : std::nullopt;
    status_.Reset();
    footerNode_.Reset();
    saved_.Reset();
    for (const auto &node : {footer, saved})
    {
        if (node)
            static_cast<void>(frame_->RemoveChild(*node));
    }
    frame_.Reset();
    texts_.Reset();
}

void EditorShell::Resize(const float frameWidth, const float scale)
{
    width_ = frameWidth;
    menus_.Resize(frameWidth, scale);
    transport_.Resize(frameWidth);
    PlaceFooter();
    if (saved_)
        saved_->Resize(frameWidth);
}

void EditorShell::PlaceFooter()
{
    if (footerNode_ == nullptr)
        return;
    constexpr float FooterHeight = layout::FooterHeight;
    footerNode_->SetBounds({-width_ * .5F, -layout::Height * .5F, width_, FooterHeight});
    footer_->Place(controls_.back, {0, 0, layout::BackWidth, FooterHeight});
    const float saveX = width_ - layout::SaveWidth;
    footer_->Place(controls_.save, {saveX, 0, layout::SaveWidth, FooterHeight});
    // The status line reads from Back to Save.
    const float left = layout::BackWidth + layout::StatusLeft;
    const Rect status{left, 0, std::max(0.0F, saveX - layout::StatusRight - left), FooterHeight};
    status_->SetBounds(editor_nodes::Line(status, theme_->Editor().status.size, FooterHeight));
    // Everything placed by the frame's width shows again.
    watches_.Forget();
}

void EditorShell::Refresh(const EditorWorkspace &state)
{
    if (footerNode_ == nullptr)
        return;
    // A skin change while the editor lives: every part takes the theme's new looks.
    if (theme_->Revision() != themeRevision_)
        Restyle();
    const auto moved = [&](const Part part) {
        return watches_.Moved(part, state.Revisions(), texts_->Revision(), width_);
    };
    if (moved(Part::Menu))
        ShowMenu(state);
    if (moved(Part::Tabs))
        ShowTabs(state);
    if (moved(Part::Status))
        ShowStatus(state);
    if (moved(Part::Captions))
        ShowCaptions(state);
    transport_.Refresh(state);
    ShowSaved(state);
}

void EditorShell::ShowSaved(const EditorWorkspace &state)
{
    if (std::exchange(shownSaves_, state.Saves()) != state.Saves())
        saved_->Show(std::wstring(texts_->Get("Editor.saved")), state.Document().SourcePath().filename().wstring());
}

void EditorShell::ShowMenu(const EditorWorkspace &state)
{
    const auto &request = state.Request();
    const auto header = state.Document().Header();
    std::wstring mode = utf8::ToWideLossy(header.Mode());
    std::ranges::transform(mode, mode.begin(), [](const wchar_t c) { return static_cast<wchar_t>(std::towupper(c)); });
    const std::wstring title =
        request.songTitle.empty() ? state.Document().SourcePath().stem().wstring() : request.songTitle;
    menus_.Show({title, request.songArtist, utf8::ToWideLossy(header.Name()), std::move(mode), !state.Creating()},
                state.Document().Dirty());
}

void EditorShell::ShowTabs(const EditorWorkspace &state)
{
    std::vector<Tab> tabs;
    for (std::size_t index = 0; index < tabKeys_.size(); ++index)
    {
        // A new difficulty opens only the tabs it can be made in until Create.
        const bool enabled = !state.Creating() || OpensWhileCreating(static_cast<EditorTab>(index));
        std::wstring caption(texts_->Get(tabKeys_[index]));
        tabs.push_back(editor_nodes::CaptionTab(std::move(caption), theme_->Editor().tabs, enabled));
    }
    menus_.ShowTabs(std::move(tabs), static_cast<std::size_t>(state.Tab()));
}

void EditorShell::ShowStatus(const EditorWorkspace &state)
{
    editor_nodes::ShowText(theme_->Fonts(), *status_, state.Status().Show(*texts_), theme_->Editor().status,
                           TextAlignment::Leading);
}

void EditorShell::ShowCaptions(const EditorWorkspace &state)
{
    const EditorTextSet texts = Editor(*texts_);
    footer_->SetText(controls_.back, std::wstring(texts_->Get("Editor.back")));
    // Save marks unsaved changes; a new difficulty's is Create.
    const std::wstring_view save = state.Document().Dirty() ? texts.saveDirty : texts.save;
    footer_->SetText(controls_.save, std::wstring(state.Creating() ? texts_->Get("Editor.create") : save));
}

EditorShell::Answer EditorShell::Handle(const Action &action, const EditorActionContext &context)
{
    if (footerNode_ == nullptr)
        return {};
    if (const auto menu = menus_.Handle(action); menu.handled)
    {
        if (menu.tab.has_value() && *menu.tab < EditorTabCount)
            context.state.SelectTab(static_cast<EditorTab>(*menu.tab));
        return {true, menu.action, {}};
    }
    auto transport = transport_.Handle(action, context);
    if (transport.handled)
        return {true, {}, std::move(transport.refused)};
    auto footer = footer_->Handle(action, context);
    return {footer.handled, {}, std::move(footer.refused)};
}

std::optional<EditorMessage> EditorShell::Update(const EditorActionContext &context)
{
    return transport_.Update(context);
}

bool EditorShell::Editing() const
{
    return transport_.Editing();
}

bool EditorShell::Contains(const Visual2DNode &node) const noexcept
{
    const bool bars = menus_.Contains(node) || transport_.Contains(node);
    return bars || editor_nodes::IsWithin(node, footerNode_.Get());
}

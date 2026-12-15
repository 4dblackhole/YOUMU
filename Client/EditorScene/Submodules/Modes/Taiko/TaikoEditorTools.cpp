#include "../../EditorSupport.h"
#include "App/AssetPaths.h"
#include "App/SkinSetSelection.h"
#include "TaikoEditorMode.h"
#include "TaikoEditorTool.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include <algorithm>
using namespace PhantomCore;

using namespace editor_ui;

namespace
{
    // Q and W pick a side; 1..5 pick a tool of the current side.
    constexpr std::uint16_t SelectSideKey = 'Q', NoteSideKey = 'W';
    constexpr std::array<std::uint16_t, GroupCount> ToolKeys{'1', '2', '3', '4', '5'};
    // A button's picture fills the strip's width left of its key; the sides' icons are smaller.
    constexpr float ToolArtWidth = 42, SideArtWidth = 30, IconSize = 20, NoteRadius = 10;
    constexpr float KeyInset = 4, KeyWidth = 10, KeySize = 12, OnBarWidth = 3, VariantMark = 5;
    constexpr std::size_t VariantColumns = 4;
    constexpr float VariantGap = 4;
    constexpr Color KeyColor{1, 1, 1, .6F}, OnFill{1, 1, 1, .2F}, VariantMarkColor{1, 1, 1, .7F}, IconOff{1, 1, 1, .7F};

    std::size_t VariantCount(Group group) noexcept
    {
        return static_cast<std::size_t>(std::ranges::count(Tools, group, &Tool::group));
    }
    // The button at index down a strip.
    Rect ButtonAt(const Rect strip, const std::size_t index) noexcept
    {
        return {strip.x, strip.y + editor_layout::ToolButtonHeight * static_cast<float>(index), strip.width,
                editor_layout::ToolButtonHeight};
    }
    // Its look: a lit button has the given fill and a gold bar at its left; its key stands at its top right.
    void Button(IEditorModeDrawing &canvas, const Rect r, const bool on, const Color onFill, const wchar_t key)
    {
        if (on)
        {
            canvas.Box(r, onFill);
            canvas.Box({r.x, r.y, OnBarWidth, r.height}, ui_colors::theme::Sun);
        }
        canvas.Text({r.x + r.width - KeyInset - KeyWidth, r.y + KeyInset, KeyWidth, KeySize}, std::wstring(1, key),
                    KeySize, on ? ui_colors::theme::Sun : KeyColor);
    }
    // A line icon in the middle of the picture's width.
    void Icon(IEditorModeDrawing &canvas, const Rect r, const float artWidth, const std::filesystem::path &image,
              const bool on)
    {
        canvas.Image({r.x + (artWidth - IconSize) * .5F + 1, r.y + (r.height - IconSize) * .5F, IconSize, IconSize},
                     image, on ? White : IconOff);
    }
    // A small corner triangle at the bottom right: the tool has variants.
    void VariantMarkAt(IEditorModeDrawing &canvas, const Rect r)
    {
        const float right = r.x + r.width - KeyInset, bottom = r.y + r.height - KeyInset;
        for (int row = 1; row <= static_cast<int>(VariantMark); ++row)
        {
            const auto width = static_cast<float>(row);
            canvas.Box({right - width, bottom - VariantMark + width - 1, width, 1}, VariantMarkColor);
        }
    }
} // namespace

void TaikoEditorMode::ActivateGroup(IEditorContext &state, std::size_t group)
{
    int next = groupTools_.at(group);
    // Pressing the current tool again cycles its variants; returning to another group keeps its variant.
    if (tool_ == next)
        next = NextInGroup(next);
    state.SelectTool(next);
}

bool TaikoEditorMode::ActivateTool(IEditorContext &state, const std::size_t index)
{
    if (PlacesNotes())
    {
        if (index >= groupTools_.size())
            return false;
        ActivateGroup(state, index);
        return true;
    }
    if (index >= SelectTools.size())
        return false;
    state.SelectTool(SelectTools[index]);
    return true;
}

void TaikoEditorMode::HandleToolKeys(IEditorContext &state, const InputState &input)
{
    for (const auto key : {SelectSideKey, NoteSideKey})
        if (input.WasKeyPressed(key))
            HandleToolKey(state, key);
    for (const auto key : ToolKeys)
        if (input.WasKeyPressed(key))
            HandleToolKey(state, key);
}

bool TaikoEditorMode::HandleToolKey(IEditorContext &state, std::uint16_t key)
{
    // A side comes back with the tool it had.
    if (key == SelectSideKey)
    {
        state.SelectTool(selectTool_);
        return true;
    }
    if (key == NoteSideKey)
    {
        state.SelectTool(groupTools_.at(noteGroup_));
        return true;
    }
    const auto found = std::ranges::find(ToolKeys, key);
    if (found == ToolKeys.end())
        return false;
    return ActivateTool(state, static_cast<std::size_t>(found - ToolKeys.begin()));
}

void TaikoEditorMode::DrawTools(IEditorModeDrawing &canvas, IEditorContext &state, const TextCatalog &catalog)
{
    areas_ = canvas.Areas();
    DrawToolButtons(canvas, state, areas_.tools);
    DrawToolOptions(canvas, state, areas_.tools, catalog);
}

void TaikoEditorMode::DrawToolButtons(IEditorModeDrawing &canvas, IEditorContext &state, const Rect panel)
{
    namespace layout = editor_layout;
    namespace theme = ui_colors::theme;
    const Rect sides{panel.x, panel.y, layout::StageStripWidth, panel.height};
    const Rect tools{sides.x + sides.width, panel.y, layout::ToolStripWidth, panel.height};
    canvas.Box(sides, theme::BrandDeep);
    canvas.Box(tools, theme::ToolStrip);
    // The sides: a lit one joins the strip of its tools.
    const bool notes = PlacesNotes();
    const std::array<std::filesystem::path, 2> sideIcons{canvas.Skin().Resolve(L"Editor/ToolMarquee.png"),
                                                         canvas.Skin().Resolve(L"Editor/ToolDraw.png")};
    for (std::size_t index = 0; index < sideIcons.size(); ++index)
    {
        const auto r = ButtonAt(sides, index);
        const bool on = (index == 1) == notes;
        const auto key = index == 0 ? SelectSideKey : NoteSideKey;
        Button(canvas, r, on, theme::ToolStrip, static_cast<wchar_t>(key));
        Icon(canvas, r, SideArtWidth, sideIcons[index], on);
        canvas.Region(r, [this, &state, key] { HandleToolKey(state, key); });
    }
    // The current side's tools.
    const std::size_t count = notes ? groupTools_.size() : SelectTools.size();
    const std::array<std::filesystem::path, SelectTools.size()> selectIcons{
        canvas.Skin().Resolve(L"Editor/ToolCursor.png"), Common(canvas.Skin(), L"Icons.search")};
    for (std::size_t index = 0; index < count; ++index)
    {
        const auto r = ButtonAt(tools, index);
        const int id = notes ? groupTools_[index] : SelectTools[index];
        Button(canvas, r, tool_ == id, OnFill, static_cast<wchar_t>(ToolKeys[index]));
        const Rect art{r.x, r.y, ToolArtWidth, r.height};
        if (notes)
        {
            ToolArt(canvas, art, id, NoteRadius);
            if (VariantCount(Find(id)->group) > 1)
                VariantMarkAt(canvas, r);
        }
        else
            Icon(canvas, r, ToolArtWidth, selectIcons[index], tool_ == id);
        canvas.Region(r, [this, &state, index] { ActivateTool(state, index); });
    }
}

void TaikoEditorMode::DrawToolOptions(IEditorModeDrawing &canvas, IEditorContext &state, const Rect panel,
                                      const TextCatalog &catalog)
{
    namespace layout = editor_layout;
    namespace theme = ui_colors::theme;
    constexpr float NameSize = 14;
    const auto texts = TaikoEditor(catalog);
    const float x = panel.x + layout::ToolOptionsX, width = layout::ToolOptionsWidth;
    const auto select = std::ranges::find(SelectTools, selectTool_);
    const std::wstring_view name = PlacesNotes()
                                       ? Name(tool_, texts.toolVariants)
                                       : texts.selectTools[static_cast<std::size_t>(select - SelectTools.begin())];
    canvas.Text({x, panel.y + layout::SidePadding, width, layout::ToolNameHeight}, std::wstring(name), NameSize,
                theme::Ink);
    const Tool *const current = Find(tool_);
    if (current == nullptr)
        return;
    // The group's variants in a row of four cells; the current one is lit.
    const float cell =
        (width - VariantGap * static_cast<float>(VariantColumns - 1)) / static_cast<float>(VariantColumns);
    float left = x;
    for (const auto &variant : Tools)
    {
        if (variant.group != current->group)
            continue;
        const Rect r{left, panel.y + layout::ToolVariantTop, cell, layout::ToolVariantHeight};
        const bool on = variant.id == tool_;
        canvas.Box(r, on ? theme::Brand : theme::RuleStrong);
        if (!on)
            canvas.Box({r.x + 1, r.y + 1, r.width - 2, r.height - 2}, White);
        ToolArt(canvas, r, variant.id, NoteRadius);
        canvas.Region(r, [&state, id = variant.id] { state.SelectTool(id); });
        left += cell + VariantGap;
    }
}

std::optional<int> TaikoEditorMode::PatternKey() const noexcept
{
    // Find/Replace patterns hold short notes only; long-note tools place nothing there.
    const auto *tool = Find(tool_);
    if (!tool)
        return std::nullopt;
    const int key = static_cast<int>(tool->note);
    const auto *note = FindTaikoNote(key);
    if (!note || note->longNote)
        return std::nullopt;
    return key;
}

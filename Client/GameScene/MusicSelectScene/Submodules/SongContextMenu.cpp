#include "SongContextMenu.h"
#include <string>

using namespace PhantomCore;

void SongContextMenu::Initialize(Visual2DCanvas &canvas, const TextCatalog &texts, const UiTheme &theme)
{
    canvas_ = &canvas;
    texts_ = &texts;
    look_ = theme.ContextMenu();
    anchor_ = canvas.Root().CreateChild("SongMenu").Id();
}

void SongContextMenu::Shutdown() noexcept
{
    Close();
    anchor_.reset();
    canvas_ = nullptr;
    texts_ = nullptr;
}

void SongContextMenu::Open(const Point at, const std::vector<Item> &items)
{
    Visual2DNode *anchor = canvas_ != nullptr && anchor_ ? canvas_->FindNode(*anchor_) : nullptr;
    if (anchor == nullptr)
        return;
    Close();
    std::vector<PopupMenuItem> rows;
    rows.reserve(items.size());
    for (const auto &item : items)
        rows.push_back({std::wstring(texts_->Get(item.textKey)), item.ruleBefore});
    const OverlayId id = OpenPopupMenu(canvas_->Overlays(), *anchor, at, rows, look_);
    if (id != 0)
        overlay_ = id;
}

void SongContextMenu::Close() noexcept
{
    if (canvas_ != nullptr && overlay_)
        static_cast<void>(canvas_->Overlays().Close(*overlay_));
    overlay_.reset();
}

bool SongContextMenu::IsOpen() const noexcept
{
    return canvas_ != nullptr && overlay_ && canvas_->Overlays().IsOpen(*overlay_);
}

bool SongContextMenu::Contains(const std::optional<NodeId> node) const noexcept
{
    if (!IsOpen() || !node)
        return false;
    const auto *content = canvas_->Overlays().Content(*overlay_);
    for (const auto *at = canvas_->FindNode(*node); at != nullptr; at = at->Parent())
        if (at == content)
            return true;
    return false;
}

std::optional<std::size_t> SongContextMenu::ProcessAction(const Action &action) const noexcept
{
    if (!anchor_ || action.source != *anchor_)
        return std::nullopt;
    return action.SelectedIndex();
}

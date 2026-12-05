#include "EditorStage.h"
#include <algorithm>
#include <utility>

using namespace PhantomCore;

void EditorStage::Detach() noexcept
{
    regions_.clear();
    visual_ = nullptr;
}

void EditorStage::Begin()
{
    regions_.clear();
    if (visual_ != nullptr)
        visual_->Clear();
}

void EditorStage::Finish()
{
    if (visual_ != nullptr)
        visual_->Finish();
}

void EditorStage::Region(const Rect rect, EditorAction action)
{
    regions_.push_back({rect, std::move(action)});
}

std::optional<EditorAction> EditorStage::ActionAt(const Point point) const
{
    const auto found = std::find_if(regions_.rbegin(), regions_.rend(),
                                    [point](const Control &region) { return region.rect.Contains(point); });
    if (found == regions_.rend())
        return std::nullopt;
    return found->click;
}

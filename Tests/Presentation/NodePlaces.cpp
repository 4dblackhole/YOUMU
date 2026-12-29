#include "NodePlaces.h"

using namespace PhantomCore;

NodePlaces::Place NodePlaces::PlaceOf(const Visual2DNode &node)
{
    // The pointer passes a hidden or disabled node and all under it, wherever they are.
    if (!node.IsVisible() || !node.IsEnabled())
        return {.id = node.Id()};
    const auto &position = node.Transform().Position();
    const auto &scale = node.Transform().Scale();
    const auto &rotation = node.Transform().Rotation();
    const Size size = node.NodeSize();
    const auto &clip = node.ClipRect();
    const Rect cut = clip.value_or(Rect{});
    return {node.Id(),
            {position.x, position.y, scale.x, scale.y, rotation.x, rotation.y, rotation.z, rotation.w, size.width,
             size.height, cut.x, cut.y, cut.width, cut.height},
            node.ZIndex(),
            clip.has_value(),
            true};
}

bool NodePlaces::Follow(const Visual2DNode &node, const Visual2DNode &except, std::size_t &index)
{
    const Place place = PlaceOf(node);
    bool changed = index == places_.size();
    if (changed)
        places_.push_back(place);
    else if (places_[index] != place)
    {
        places_[index] = place;
        changed = true;
    }
    if (changed && changedNode_.empty())
        changedNode_ = node.Name();
    ++index;
    if (!place.open)
        return changed;
    for (const auto &child : node.Children())
        if (child.get() != &except)
            changed = Follow(*child, except, index) || changed;
    return changed;
}

bool NodePlaces::TakeChanged(const Visual2DNode &root, const Visual2DNode &except)
{
    changedNode_.clear();
    std::size_t count = 0;
    const bool changed = Follow(root, except, count);
    const bool fewer = count < places_.size();
    places_.resize(count);
    return changed || fewer;
}

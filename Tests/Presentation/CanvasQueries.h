#pragma once

// Finds nodes on the Canvases of a screen manager, for tests that drive whole Scenes. Every Scene makes new Canvases
// with later ids (ids are never reused), so a fixed id finds another Scene's Canvas, or none: look a Canvas up by a
// node it holds instead.

#include "PhantomCore.h"

#include <string_view>

// Every Canvas id the Scenes and screens of one test can take; ids are issued from 1 upward.
inline constexpr PhantomCore::ScreenCanvasId MaximumTestCanvasId = 2048;

// The first node of that name in node's tree (node included); null when there is none.
[[nodiscard]] inline const PhantomCore::Visual2DNode *FindNamedNode(const PhantomCore::Visual2DNode &node,
                                                                   const std::string_view name)
{
    if (node.Name() == name)
        return &node;
    for (const auto &child : node.Children())
        if (const auto *found = FindNamedNode(*child, name))
            return found;
    return nullptr;
}

// Calls visit(canvas) for every live Canvas of the manager, in id order.
template <class Visit> void ForEachTestCanvas(const PhantomCore::ScreenVisual2DManager &visuals, Visit &&visit)
{
    for (PhantomCore::ScreenCanvasId id = 1; id <= MaximumTestCanvasId; ++id)
        if (const auto *canvas = visuals.FindCanvas(id))
            visit(*canvas);
}

// The first Canvas of the manager with a node of that name; null when none has one.
[[nodiscard]] inline const PhantomCore::Visual2DCanvas *FindCanvasWith(const PhantomCore::ScreenVisual2DManager &visuals,
                                                                      const std::string_view name)
{
    for (PhantomCore::ScreenCanvasId id = 1; id <= MaximumTestCanvasId; ++id)
        if (const auto *canvas = visuals.FindCanvas(id); canvas != nullptr && FindNamedNode(canvas->Root(), name))
            return canvas;
    return nullptr;
}

// The first node of that name on any Canvas of the manager.
[[nodiscard]] inline const PhantomCore::Visual2DNode *FindOnCanvases(const PhantomCore::ScreenVisual2DManager &visuals,
                                                                    const std::string_view name)
{
    const auto *canvas = FindCanvasWith(visuals, name);
    return canvas ? FindNamedNode(canvas->Root(), name) : nullptr;
}

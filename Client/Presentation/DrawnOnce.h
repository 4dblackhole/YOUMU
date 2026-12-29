#pragma once
#include "PhantomCore.h"
#include <string>
#include <vector>

// Rectangles that stay as they are (the result screen's graphs and judgement ring, the difficulty panel's graph) shown
// as one image, drawn once: they are thousands, and the screen draws every frame.
struct DrawnOnce
{
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> node;
    // What node shows; its keeper ends it after the node. Empty when node draws the rectangles themselves.
    PhantomCore::ImageLease image;
};

// Where a node that is not rotated stands in the window, in physical pixels.
struct WindowPlace
{
    PhantomCore::Point corner; // Its bottom left corner, from the window's.
    float scale{1};            // Pixels of one unit of the node.
};

// Shows the rectangles in a new child of parent, which stands at place. area is the part of parent (Y up) they lie in.
// The image is made for this place: a parent that moves by other than whole pixels or changes its scale needs a new
// one. Without visuals (tests) or an image (no texture for it) the child draws the rectangles themselves.
[[nodiscard]] DrawnOnce ShowDrawnOnce(PhantomCore::ScreenVisual2DManager *visuals, PhantomCore::Visual2DNode &parent,
                                      const WindowPlace &place, PhantomCore::Rect area,
                                      std::vector<PhantomCore::RectanglePrimitive> rectangles, std::string name);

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

// Shows the rectangles in a new child of parent, a laid out node of canvas that is not rotated. area is the part of
// parent (Y up) they lie in. The image is made for the place parent has now: a parent that moves or scales by other
// than whole pixels needs a new one. Without visuals (tests) or an image (no texture for it) the child draws the
// rectangles themselves.
[[nodiscard]] DrawnOnce ShowDrawnOnce(PhantomCore::ScreenVisual2DManager *visuals, const PhantomCore::Visual2DCanvas &canvas,
                                      PhantomCore::Visual2DNode &parent, PhantomCore::Rect area,
                                      std::vector<PhantomCore::RectanglePrimitive> rectangles, std::string name);

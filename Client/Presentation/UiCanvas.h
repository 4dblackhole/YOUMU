#pragma once
#include "PhantomCore.h"

// The logical screen the screens are authored on (UI-02): 1280x720, top-left origin, Y down. A wider window widens
// the logical width (CanvasScaleMode::FixedHeight) up to MaximumWidth (32:9); the height never changes.
namespace ui_canvas
{
    inline constexpr PhantomCore::Size ReferenceSize{1280.0F, 720.0F};
    inline constexpr float MaximumWidth = 2560.0F;
}

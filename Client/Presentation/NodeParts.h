#pragma once
#include "PhantomCore.h"

#include "Contract/ContractFailure.h"

// What a screen part needs from the nodes and canvas it made itself. Each is a mistake in the code that made the node
// when it is missing, never a condition of the player's data, so the one place that says so ends the program
// (FailContract).
namespace ui_node
{
    // The component the node was made with (a sprite node's SpriteVisualComponent, a label's TextVisualComponent).
    template <class Component> [[nodiscard]] Component &Require(PhantomCore::Visual2DNode &node)
    {
        Component *component = node.GetComponent<Component>();
        if (component == nullptr)
            FailContract("A UI node is missing a component it was made with.");
        return *component;
    }

    [[nodiscard]] inline PhantomCore::TextVisualComponent &TextOf(PhantomCore::Visual2DNode &node)
    {
        return Require<PhantomCore::TextVisualComponent>(node);
    }

    // A sprite of one colour in every state.
    inline void PaintSprite(PhantomCore::Visual2DNode &node, const PhantomCore::Color colour)
    {
        PhantomCore::VisualStyle style{};
        style.normal = style.hovered = style.pressed = style.disabled = colour;
        Require<PhantomCore::SpriteVisualComponent>(node).SetStyle(style);
    }

    // The canvas a handle made by CreateOwnedCanvas holds; it has none only when the engine could not create one.
    [[nodiscard]] inline PhantomCore::Visual2DCanvas &RequireCanvas(PhantomCore::ScreenCanvasHandle &handle)
    {
        PhantomCore::Visual2DCanvas *canvas = handle.Get();
        if (canvas == nullptr)
            FailContract("The engine could not create a screen canvas."); // nothing to show instead
        return *canvas;
    }
}

#pragma once
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include <string>
#include <vector>

// What the editor's engine-control parts (the shell, the menu bar, forms) do the same way, in one place.
namespace editor_nodes
{
    // node's label shows text in look: its faces pick by the text, or the theme's faces by the text when the look
    // names none. The text is set only when it changed.
    void ShowText(const UiFonts &fonts, PhantomCore::Visual2DNode &node, std::wstring text,
                  const PhantomCore::ControlTextStyle &look, PhantomCore::TextAlignment alignment);
    // A tab as wide as its caption in the look's text size, and the width of a row of tabs gap apart.
    [[nodiscard]] PhantomCore::Tab CaptionTab(std::wstring caption, const PhantomCore::TabStyle &look, bool enabled);
    [[nodiscard]] float TabsWidth(const std::vector<PhantomCore::Tab> &tabs, float gap) noexcept;
    // rect from the top-left of a parent height high to the parent's own Y-up coordinates.
    [[nodiscard]] PhantomCore::Rect Within(PhantomCore::Rect rect, float height) noexcept;
    // The same for a line of text size high, centred in rect.
    [[nodiscard]] PhantomCore::Rect Line(PhantomCore::Rect rect, float size, float height) noexcept;
    // Whether node is root or one of its descendants (null root: never).
    [[nodiscard]] bool IsWithin(const PhantomCore::Visual2DNode &node, const PhantomCore::Visual2DNode *root) noexcept;
    // A number for a field: fixed point with up to six decimals and no trailing zeros (1000000, 1234.5, -0.25).
    [[nodiscard]] std::wstring NumberText(double value);
    // A whole number for a field: rounded half away from zero, in fixed point at any size (2585410.333 is 2585410,
    // 12345678.9 is 12345679, -0.4 is 0).
    [[nodiscard]] std::wstring WholeNumberText(double value);
    // Minutes, seconds and milliseconds (0:27.191, −0:00.500).
    [[nodiscard]] std::wstring TimeText(double milliseconds);
} // namespace editor_nodes

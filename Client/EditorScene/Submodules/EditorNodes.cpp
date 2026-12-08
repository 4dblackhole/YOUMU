#include "EditorNodes.h"
#include <cmath>
#include <format>

using namespace PhantomCore;

void editor_nodes::ShowText(const UiFonts &fonts, Visual2DNode &node, std::wstring text, const ControlTextStyle &look,
                            const TextAlignment alignment)
{
    auto &label = *node.GetComponent<TextVisualComponent>();
    label.SetFont(look.fonts == TextFontSet{} ? fonts.Text(text) : look.fonts.For(text));
    label.SetFontSize(look.size);
    label.SetFontWeight(look.weight);
    label.SetTextColor(look.color);
    label.SetHorizontalAlignment(alignment);
    if (label.Text() != text)
        label.SetText(std::move(text));
}

bool editor_nodes::IsWithin(const Visual2DNode &node, const Visual2DNode *root) noexcept
{
    for (const Visual2DNode *at = &node; at != nullptr; at = at->Parent())
    {
        if (at == root)
            return true;
    }
    return false;
}

std::wstring editor_nodes::WholeNumberText(const double value)
{
    // Rounded first, so no fraction is left for the format's own rounding.
    const std::wstring text = std::format(L"{:.0f}", std::round(value));
    // -0 reads as 0.
    return text == L"-0" ? std::wstring(L"0") : text;
}

std::wstring editor_nodes::NumberText(const double value)
{
    std::wstring text = std::format(L"{:.6f}", value);
    text.erase(text.find_last_not_of(L'0') + 1);
    if (!text.empty() && text.back() == L'.')
        text.pop_back();
    // -0 reads as 0.
    return text == L"-0" ? std::wstring(L"0") : text;
}

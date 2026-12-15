#include "EditorNodes.h"
#include "Presentation/DisplayText.h"
#include <cmath>
#include <cstdint>
#include <format>
#include <utility>

using namespace PhantomCore;

namespace
{
    // Room a tab keeps beyond its caption's estimated width; a line of text's height over its size.
    constexpr float TabRoom = 2, LineShare = 1.36F;
} // namespace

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

Tab editor_nodes::CaptionTab(std::wstring caption, const TabStyle &look, const bool enabled)
{
    const float width = EstimateTextWidth(caption, look.text.size) + TabRoom;
    return {std::move(caption), width, enabled};
}

float editor_nodes::TabsWidth(const std::vector<Tab> &tabs, const float gap) noexcept
{
    float width = 0;
    for (const Tab &tab : tabs)
        width += tab.width;
    return width + gap * static_cast<float>(tabs.empty() ? 0 : tabs.size() - 1);
}

Rect editor_nodes::Within(const Rect rect, const float height) noexcept
{
    return {rect.x, height - rect.y - rect.height, rect.width, rect.height};
}

Rect editor_nodes::Line(const Rect rect, const float size, const float height) noexcept
{
    const float line = size * LineShare;
    return Within({rect.x, rect.y + (rect.height - line) * .5F, rect.width, line}, height);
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

std::wstring editor_nodes::TimeText(const double milliseconds)
{
    const auto rounded = static_cast<std::int64_t>(std::llround(milliseconds));
    const auto absolute = rounded < 0 ? -rounded : rounded;
    const auto sign = rounded < 0 ? display_text::Minus : std::wstring_view{};
    return std::format(L"{}{}:{:02}.{:03}", sign, absolute / 60'000, absolute / 1000 % 60, absolute % 1000);
}

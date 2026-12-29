#include "DifficultyParameterList.h"
#include "Presentation/UiKit.h"
#include "SongSelectLayout.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <string>
#include <string_view>

using namespace PhantomCore;
using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;
    constexpr float RowHeight = 22, TextSize = 13, Inset = 12, Gap = 16, WheelStep = RowHeight * 2;

    // The names and texts of a parameter file are ASCII.
    [[nodiscard]] std::wstring Wide(const std::string_view text) { return {text.begin(), text.end()}; }

    // A number with a fraction is shown with at most this many significant digits; the module writes every digit.
    constexpr int SignificantDigits = 4;
    [[nodiscard]] std::string Shown(const std::string &text)
    {
        double number = 0;
        const auto *const end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, number);
        const bool whole = parsed.ec == std::errc{} && parsed.ptr == end;
        if (!whole || number == 0 || text.find('.') == std::string::npos)
            return text;
        const int leading = static_cast<int>(std::floor(std::log10(std::abs(number)))) + 1;
        auto shown = std::format("{:.{}f}", number, std::max(SignificantDigits - leading, 0));
        if (shown.find('.') == std::string::npos)
            return shown;
        shown.erase(shown.find_last_not_of('0') + 1);
        if (shown.ends_with('.'))
            shown.pop_back();
        return shown;
    }
} // namespace

DifficultyParameterList::DifficultyParameterList(const UiTheme &theme, Visual2DNode &body)
    : theme_(theme), body_(body), area_(CreatePanel(body, {}, "Difficulty.Parameters")),
      view_(ui_kit::ScrollView(*area_, {}, ScrollAxis::Vertical, WheelStep, "View")),
      scrollbar_(ui_kit::Scrollbar(theme, *view_, {}, "Scroll"))
{
    ApplyFlatStyle(*area_, theme::Chip);
}

void DifficultyParameterList::Layout(const Rect area)
{
    area_->SetBounds(TopLeft(area, body_->NodeSize().height));
    view_->SetBounds({0, Inset, area.width, area.height - 2 * Inset});
    const float thickness = theme_->Scrollbar(ScrollAxis::Vertical).thickness;
    scrollbar_->SetBounds({area.width - thickness, 0, thickness, area.height - 2 * Inset});
}

void DifficultyParameterList::SetVisible(const bool visible)
{
    area_->SetVisible(visible);
}

void DifficultyParameterList::Show(const std::span<const DifficultyParameter> parameters)
{
    if (filled_)
        return;
    filled_ = true;
    auto &view = ui_kit::View(*view_);
    auto &content = view.Content();
    const auto size = view_->NodeSize();
    const float width = size.width - 2 * Inset;
    float top = 0;
    const auto place = [&](Visual2DNode &label) {
        label.SetBounds({Inset, size.height - top - RowHeight, width, RowHeight});
    };
    for (const auto &[name, text] : parameters)
    {
        const auto shownName = Wide(name), shownText = Wide(Shown(text));
        place(CreateCaption(theme_->Fonts(), content, {}, shownName, TextSize, 600, theme::Caption, "Name"));
        const bool beside = EstimateCaptionWidth(shownName, TextSize) + Gap + EstimateCaptionWidth(shownText, TextSize) <= width;
        if (!beside)
            top += RowHeight;
        place(CreateNumber(theme_->Fonts(), content, {}, shownText, TextSize, 500, theme::Ink, "Value",
                           TextAlignment::Trailing, false));
        top += RowHeight;
    }
    view.SetContentLength(top);
}

std::uint64_t DifficultyParameterList::ScrollRevision() const
{
    return ui_kit::View(*view_).Revision();
}

#include "Presentation/ExportProgressView.h"

#include "Presentation/UiColors.h"

#include <algorithm>
#include <utility>

using namespace PhantomCore;

namespace
{
    constexpr float BarHeight = 6, IconSize = 16;
    constexpr auto Ink = ui_colors::theme::BrandText;
    [[nodiscard]] constexpr Color Faint(const float alpha) noexcept { return {Ink.red, Ink.green, Ink.blue, alpha}; }
} // namespace

void ExportProgressView::Create(Visual2DNode &parent, const UiFonts &fonts, const Layout &layout,
                                const ImageHandle cancelIcon, const std::string &name)
{
    layout_ = layout;
    root_ = Borrowed<Visual2DNode>(parent.CreateChild(name));
    percent_ = Borrowed<Visual2DNode>(CreateLabel(*root_, {}, L"", name + ".Percent"));
    auto &text = *percent_->GetComponent<TextVisualComponent>();
    auto face = fonts.Number(800, false);
    text.SetFont(std::move(face.font));
    text.SetFontWeight(face.weight);
    text.SetFontSize(layout.percentSize);
    text.SetTextColor(Ink);
    text.SetHorizontalAlignment(TextAlignment::Leading);
    const auto bar = [&](const char *const part, const Color color) {
        auto &panel = CreatePanel(*root_, {}, name + part);
        auto &visual = *panel.GetComponent<SpriteVisualComponent>();
        visual.SetTint(color);
        visual.SetCornerRadius(0);
        return Borrowed<Visual2DNode>(panel);
    };
    track_ = bar(".Track", ui_colors::theme::Rule);
    fill_ = bar(".Fill", Ink);
    cancel_ = Borrowed<Visual2DNode>(CreateButton(*root_, {}, L"", name + ".Cancel"));
    auto &shape = *cancel_->GetComponent<SpriteVisualComponent>();
    shape.SetStyle({Faint(0), Faint(.1F), Faint(.2F), Faint(0)});
    shape.SetCornerRadius(0);
    icon_ = Borrowed<Visual2DNode>(CreateSprite(*cancel_, {}, cancelIcon, name + ".CancelIcon"));
    icon_->GetComponent<SpriteVisualComponent>()->SetTint(Ink);
    root_->SetVisible(false);
}

void ExportProgressView::SetBounds(const Rect bounds)
{
    root_->SetBounds(bounds);
    const float barTop = (bounds.height - BarHeight) * .5F;
    percent_->SetBounds({layout_.percentLeft, 0, layout_.barLeft - layout_.percentLeft, bounds.height});
    track_->SetBounds({layout_.barLeft, barTop, layout_.barWidth, BarHeight});
    fill_->SetBounds({layout_.barLeft, barTop, fill_->NodeSize().width, BarHeight});
    cancel_->SetBounds({bounds.width - layout_.cancelWidth, 0, layout_.cancelWidth, bounds.height});
    icon_->SetBounds({(layout_.cancelWidth - IconSize) * .5F, (bounds.height - IconSize) * .5F, IconSize, IconSize});
}

void ExportProgressView::Show(const std::optional<double> share, const TextCatalog &texts)
{
    root_->SetVisible(share.has_value());
    if (!share)
        return;
    const double shown = std::clamp(*share, 0.0, 1.0);
    fill_->SetSize({layout_.barWidth * static_cast<float>(shown), BarHeight});
    const int percent = static_cast<int>(shown * 100.0);
    auto written = texts.Format("VideoExport.progressFormat", percent);
    auto &text = *percent_->GetComponent<TextVisualComponent>();
    if (text.Text() != written)
        text.SetText(std::move(written));
}

void ExportProgressView::Release() noexcept
{
    for (auto *const node : {&icon_, &cancel_, &fill_, &track_, &percent_, &root_})
        node->Reset();
}

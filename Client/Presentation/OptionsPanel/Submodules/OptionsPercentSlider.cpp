#include "OptionsPercentSlider.h"
#include "OptionsPanelStyle.h"
#include "Presentation/UiKit.h"

#include <cmath>
#include <cstdlib>

using namespace PhantomCore;

using namespace options_ui;
namespace
{
    // Captioned slider: the caption above, a 256 wide track and the percentage on the right. Inline slider
    // (volumes): caption, a shorter track and the percentage on one row.
    constexpr float TrackWidth = 256, ValueGap = 8, InlineCaptionWidth = 104, InlineValueWidth = 48;
    constexpr float InlineTrackWidth = FieldWidth - InlineCaptionWidth - ValueGap - InlineValueWidth;
} // namespace

void OptionsPercentSlider::Create(OptionsContext &context, const Binding binding, const std::string &name,
                                  const std::optional<float> inlineTop)
{
    binding_ = binding;
    auto &content = context.Content();
    const float contentHeight = context.ContentHeight();
    float controlTop = 0, trackLeft = ContentLeft, trackWidth = TrackWidth, height = ControlHeight;
    if (inlineTop)
    {
        controlTop = *inlineTop;
        trackWidth = InlineTrackWidth;
        height = InlineRowHeight;
        trackLeft = ContentLeft + InlineCaptionWidth;
        label_ = CreateCaption(context.Fonts(), content, {ContentLeft, controlTop, InlineCaptionWidth,
                                                          InlineRowHeight}, 13, 600,
                                LabelColor, name + ".Label");
    }
    else
    {
        const float top = context.NextField(ControlHeight);
        controlTop = top + ControlOffset;
        label_ = CreateFieldLabel(context.Fonts(), content, top, name + ".Label");
    }
    // The slider runs to the field's right end: the track, then the percentage.
    const float width = ContentLeft + FieldWidth - trackLeft;
    slider_ = ui_kit::Slider(context.Theme().PercentSlider(), content,
                              TopLeft({trackLeft, controlTop, width, height}, contentHeight),
                              SliderRange{0.0F, static_cast<float>(binding_.maximum), 1.0F},
                              static_cast<float>(binding_.read(context.Settings().Values())),
                              width - trackWidth - ValueGap, name);
    themeRevision_ = context.Theme().Revision();
}

void OptionsPercentSlider::Refresh(const OptionsContext &context)
{
    if (slider_ == nullptr)
        return;
    SetCaption(context.Fonts(), *label_, std::wstring(context.Texts().Get(binding_.textKey)));
    auto &slider = ui_kit::SliderOf(*slider_);
    // A new theme (a new skin's slider pictures) restyles the slider; its value place stays as it was made.
    if (themeRevision_ != context.Theme().Revision())
    {
        themeRevision_ = context.Theme().Revision();
        auto style = context.Theme().PercentSlider();
        style.valueWidth = slider.Style().valueWidth;
        slider.SetStyle(std::move(style));
    }
    // A drag in progress shows its own value until the release saves it.
    if (!slider.IsDragging())
        slider.SetValue(static_cast<float>(binding_.read(context.Settings().Values())));
}

bool OptionsPercentSlider::IsDragging() const
{
    return slider_ != nullptr && ui_kit::SliderOf(*slider_).IsDragging();
}

bool OptionsPercentSlider::ProcessAction(OptionsContext &context, const Action &action)
{
    if (slider_ == nullptr || action.source != slider_->Id())
        return false;
    const auto dragged = static_cast<float>(action.Value().value_or(0.0));
    if (action.Type() == ActionType::ValueChanged)
    {
        context.CollapseCombos();
        // A drag near the mark shows the mark, and the release reports it.
        if (const int landed = Landed(dragged); static_cast<float>(landed) != dragged)
            ui_kit::SliderOf(*slider_).SetValue(static_cast<float>(landed));
        return true;
    }
    if (action.Type() != ActionType::ValueCommitted)
        return true;
    // One save per drag: Option.ini is written when the button is released.
    const int value = Landed(dragged);
    if (value != binding_.read(context.Settings().Values()))
    {
        auto candidate = context.Settings().Values();
        binding_.write(candidate, value);
        context.Save(candidate);
    }
    Refresh(context);
    context.RefreshStatus();
    return true;
}

int OptionsPercentSlider::Landed(const float value) const
{
    const int whole = static_cast<int>(std::lround(value));
    if (!binding_.mark || slider_ == nullptr)
        return whole;
    // The values one track unit covers: a pointer step of one unit can pass over that many.
    const auto &slider = ui_kit::SliderOf(*slider_);
    const auto &look = slider.Style();
    const float travel = slider_->NodeSize().width - look.valueWidth - look.valueGap - look.knobSize.width;
    const int reach = travel > 0 ? static_cast<int>(std::ceil(static_cast<float>(binding_.maximum) / travel)) : 0;
    return std::abs(whole - *binding_.mark) <= reach ? *binding_.mark : whole;
}

void OptionsPercentSlider::Shutdown() noexcept
{
    label_.Reset();
    slider_.Reset();
}

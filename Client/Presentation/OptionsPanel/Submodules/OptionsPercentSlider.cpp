#include "OptionsPercentSlider.h"
#include "OptionsPanelStyle.h"
#include "Presentation/UiKit.h"

#include <cmath>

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
        label_ = &CreateCaption(context.Fonts(), content, {ContentLeft, controlTop, InlineCaptionWidth, InlineRowHeight}, 13, 600,
                                LabelColor, name + ".Label");
    }
    else
    {
        const float top = context.NextField(ControlHeight);
        controlTop = top + ControlOffset;
        label_ = &CreateFieldLabel(context.Fonts(), content, top, name + ".Label");
    }
    // The slider runs to the field's right end: the track, then the percentage.
    const float width = ContentLeft + FieldWidth - trackLeft;
    slider_ = &ui_kit::Slider(context.Theme().PercentSlider(), content,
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
    if (action.Type() == ActionType::ValueChanged)
    {
        context.CollapseCombos();
        return true;
    }
    if (action.Type() != ActionType::ValueCommitted)
        return true;
    // One save per drag: Option.ini is written when the button is released.
    const int value = static_cast<int>(std::lround(action.Value().value_or(0.0F)));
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


void OptionsPercentSlider::Shutdown() noexcept
{
    label_ = slider_ = nullptr;
}

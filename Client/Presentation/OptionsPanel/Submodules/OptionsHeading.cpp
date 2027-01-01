#include "OptionsHeading.h"
#include "OptionsPanelStyle.h"

using namespace PhantomCore;

using namespace options_ui;

void OptionsHeading::Create(OptionsContext &context, const std::string &name)
{
    const float top = context.NextBareField(HeadingHeight) + HeadingDrop;
    auto &content = context.Content();
    caption_ = CreateCaption(context.Fonts(), content, {ContentLeft, top, FieldWidth, HeadingCaptionHeight},
                             HeadingSize, HeadingWeight, SmallHeadingColor, "Options.Heading." + name);
    line_ = CreateSprite(content, {}, {}, "Options.Heading." + name + ".Line");
    SetPanelColor(*line_, HeadingLineColor);
}

void OptionsHeading::Refresh(const OptionsContext &context, const std::string_view textKey)
{
    SetCaption(context.Fonts(), *caption_, std::wstring(context.Texts().Get(textKey)));
    Update();
}

void OptionsHeading::Update()
{
    const auto caption = caption_->Bounds();
    const float left = CaptionWidth(*caption_) + HeadingLineGap;
    const Rect line{caption.x + left, caption.y + (caption.height - HeadingLineHeight) * 0.5F, caption.width - left,
                    HeadingLineHeight};
    if (line.x != line_->Bounds().x || line.y != line_->Bounds().y)
        line_->SetBounds(line);
}

void OptionsHeading::Shutdown() noexcept
{
    caption_.Reset();
    line_.Reset();
}

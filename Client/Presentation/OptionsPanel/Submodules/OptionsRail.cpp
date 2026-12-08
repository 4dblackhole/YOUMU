#include "OptionsPanelStyle.h"
#include "Presentation/OptionsPanel.h"
#include "Presentation/UiKit.h"
#include "Presentation/SkinVisualComponent.h"
#include <algorithm>
#include <cmath>

using namespace PhantomCore;

using namespace options_ui;
namespace
{
    constexpr std::array SectionNames{"General", "Display", "Audio", "Input"};
    constexpr std::array SectionIcons{"Icons.settings", "Icons.display", "Icons.volume", "Icons.keyboard"};
    constexpr Color Transparent{1, 1, 1, 0};
    constexpr auto RailHover = ui_colors::Rgb(0xFFFFFF, .07F), RailOn = ui_colors::Rgb(0xFFFFFF, .11F);
    // A rail click scrolls a section's top to the body's top; the spy uses the same margin.
    constexpr float SectionSpyMargin = 24;
} // namespace

void OptionsPanel::CreateRail()
{
    rail_ = CreatePanel(*panel_, TopLeft({0, 0, RailWidth, PanelHeight}, PanelHeight), "Options.Rail");
    rail_->SetZIndex(30);
    SetPanelColor(*rail_, RailColor);
    BindPart(*rail_, "Rail");
    rail_->AddComponent<RectangleCollider2DComponent>();
    rail_->AddComponent<PointerReceiverComponent>();
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        auto &section = sections_[i];
        const float top = RailButtonTop + RailButtonHeight * static_cast<float>(i);
        // Buttons keep the expanded width; the rail's clip shows only the icon column while collapsed.
        section.railButton = CreateButton(*rail_, TopLeft({0, top, RailExpandedWidth, RailButtonHeight}, PanelHeight),
                                           L"", std::string("Options.Rail.") + SectionNames[i]);
        SetColors(*section.railButton, Transparent, RailHover, RailOn, Transparent);
        BindPart(*section.railButton, "RailButton");
        auto &marker = CreateSprite(*section.railButton, TopLeft({0, 0, 4, RailButtonHeight}, RailButtonHeight), {},
                                    "Marker");
        SetPanelColor(marker, ui_colors::theme::Sun);
        section.railIcon = CreateIcon(*section.railButton, {20, (RailButtonHeight - RailIconSize) * 0.5F,
                                                             RailIconSize, RailIconSize},
                                       SectionIcons[i], RailIdleColor, "Icon");
        section.railLabel = CreateCaption(theme_->Fonts(), *section.railButton, {62, 0, RailExpandedWidth - 74,
                                                                                 RailButtonHeight}, 15,
                                           800, ui_colors::White, "Label");
    }
    ApplyRailWidth();
}

void OptionsPanel::LayoutSections()
{
    // Each section is its header and its category's fields, which say their own heights.
    float top = 0;
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        float height = SectionPaddingTop + SectionHeaderHeight + SectionPaddingBottom;
        for (const float field : categories_[i]->FieldHeights())
            height += field;
        sections_[i].top = top;
        sections_[i].height = height;
        top += height;
    }
    contentHeight_ = top;
}

void OptionsPanel::CreateSections()
{
    LayoutSections();
    content_->SetSize({BodyWidth, contentHeight_});
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        CreateSectionHeader(i);
        layoutCursor_ = sections_[i].top + SectionPaddingTop + SectionHeaderHeight;
        categories_[i]->Create();
        const float end = layoutCursor_ + SectionPaddingBottom;
        if (std::abs(end - (sections_[i].top + sections_[i].height)) > 0.5F)
            throw std::logic_error("Options section fields must match the section layout.");
    }
    UpdateContentLayout();
}

void OptionsPanel::CreateSectionHeader(const std::size_t index)
{
    auto &section = sections_[index];
    const float top = section.top;
    if (index > 0)
    {
        section.rule = CreateSprite(*content_, TopLeft({ContentLeft, top, FieldWidth, 1}, contentHeight_), {},
                                     std::string("Options.Section.") + SectionNames[index] + ".Rule");
        SetPanelColor(*section.rule, ui_colors::theme::Rule);
    }
    const float headerTop = top + SectionPaddingTop;
    section.headerIcon = CreateIcon(*content_, {ContentLeft, headerTop + 2, 22, 22}, SectionIcons[index],
                                     ui_colors::theme::Brand,
                                     std::string("Options.Section.") + SectionNames[index] + ".Icon");
    section.headerLabel = CreateCaption(theme_->Fonts(), *content_, {ContentLeft + 32, headerTop, FieldWidth - 32,
                                                                     SectionHeaderHeight},
                                         20, 900, HeadingColor,
                                         std::string("Options.Section.") + SectionNames[index]);
}

float OptionsPanel::NextField(const float controlHeight)
{
    const float top = layoutCursor_ + FieldGap;
    layoutCursor_ += FieldHeight(controlHeight);
    return top;
}

float OptionsPanel::NextInlineRows(const std::size_t rows)
{
    const float top = layoutCursor_ + FieldGap;
    layoutCursor_ += InlineRowsHeight(rows);
    return top;
}

void OptionsPanel::RefreshRail()
{
    if (rail_ == nullptr)
        return;
    // The lit section's part changes only when the section does; hover colours follow every frame.
    const bool sectionChanged = railSkinSection_ != activeSection_;
    railSkinSection_ = activeSection_;
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        auto &section = sections_[i];
        const bool active = i == activeSection_;
        if (sectionChanged)
        {
            SetSkinBaseStyle(*section.railButton, VisualStyle{active ? RailOn : Transparent,
                                                              active ? RailOn : RailHover, RailOn, Transparent});
            BindPart(*section.railButton, active ? "RailButton.On" : "RailButton");
            for (const auto &child : section.railButton->Children())
                if (child->Name() == "Marker")
                    child->SetVisible(active);
        }
        const bool lit = active || section.railButton->IsHovered();
        const auto colour = lit ? ui_colors::White : RailIdleColor;
        TintIcon(*section.railIcon, colour);
        RequireComponent<TextVisualComponent>(*section.railLabel).SetTextColor(colour);
    }
}

void OptionsPanel::UpdateRailExpansion(const double deltaSeconds)
{
    if (railPointerInside_ && ModalCategory() == nullptr)
        railHoverSeconds_ += static_cast<float>(deltaSeconds);
    else
        railHoverSeconds_ = 0.0F;
    const bool hovered = railHoverSeconds_ >= RailExpandDelaySeconds;
    const bool expand = targetOpen_ && (railKeyboard_ || hovered);
    if (expand == railExpanded_)
        return;
    railExpanded_ = expand;
    ApplyRailWidth();
    hitTestDirty_ = true;
}

void OptionsPanel::ApplyRailWidth()
{
    // The expanded rail covers the body; section names appear only then.
    const float width = railExpanded_ ? RailExpandedWidth : RailWidth;
    rail_->SetBounds(TopLeft({0, 0, width, PanelHeight}, PanelHeight));
    rail_->SetClipRect({0, 0, width, PanelHeight});
    for (const auto &section : sections_)
        section.railLabel->SetVisible(railExpanded_);
}

void OptionsPanel::ScrollToSection(const std::size_t index)
{
    if (index >= sections_.size())
        return;
    CancelKeyboardEdit();
    CollapseCombos();
    heldSection_ = index;
    static_cast<void>(View().SetOffset(sections_[index].top));
    dragging_ = false;
    previousDragPoint_.reset();
    UpdateContentLayout();
    hitTestDirty_ = true;
}

void OptionsPanel::StepSection(const int delta)
{
    const auto last = static_cast<int>(sections_.size()) - 1;
    const auto next = std::clamp(static_cast<int>(activeSection_) + delta, 0, last);
    railKeyboard_ = true;
    ScrollToSection(static_cast<std::size_t>(next));
}

void OptionsPanel::SpySection()
{
    if (heldSection_)
    {
        activeSection_ = *heldSection_;
        return;
    }
    // The section hanging at the top is lit; at the very bottom the last one is.
    const float maximum = View().MaximumOffset(), offset = View().Offset();
    std::size_t current = 0;
    if (maximum > 0.0F && offset >= maximum - 2.0F)
        current = sections_.size() - 1;
    else
        for (std::size_t i = 0; i < sections_.size(); ++i)
            if (sections_[i].top <= offset + SectionSpyMargin)
                current = i;
    activeSection_ = current;
}

std::vector<PhantomCore::Visual2DNode *> OptionsPanel::Combos() const
{
    std::vector<PhantomCore::Visual2DNode *> combos;
    for (const auto &category : categories_)
        category->AppendCombos(combos);
    return combos;
}

void OptionsPanel::CollapseCombos()
{
    for (auto *node : Combos())
        if (node)
            ui_kit::DropdownOf(*node).Close();
}

bool OptionsPanel::AnyComboExpanded() const
{
    return std::ranges::any_of(Combos(), [](PhantomCore::Visual2DNode *node) {
        return node != nullptr && ui_kit::DropdownOf(*node).IsOpen();
    });
}

void OptionsPanel::UpdateContentLayout()
{
    viewportHeight_ = PanelHeight - HeaderHeight - footerHeight_;
    viewport_->SetBounds({BodyLeft, footerHeight_, BodyWidth, viewportHeight_});
    auto &view = View();
    view.SetViewportLength(viewportHeight_);
    view.SetContentLength(contentHeight_);
    content_->SetBounds({0, viewportHeight_ - contentHeight_, BodyWidth, contentHeight_});
    UpdateScrollbar();
    SpySection();
    RefreshRail();
    followedRevision_ = view.Revision();
}

// The bar runs down the drawer's right edge, the right end of the body.
void OptionsPanel::UpdateScrollbar()
{
    const float thickness = theme_->Scrollbar(ScrollAxis::Vertical).thickness;
    scrollbar_->SetBounds({BodyWidth - thickness, 0, thickness, viewportHeight_});
}

ScrollViewComponent &OptionsPanel::View() const
{
    return ui_kit::View(*viewport_);
}

bool OptionsPanel::BarDragging() const
{
    const auto *bar = scrollbar_->GetComponent<ScrollbarComponent>();
    return bar != nullptr && bar->IsDragging();
}

bool OptionsPanel::CanProcessAction(NodeId source) const noexcept
{
    const auto *node = canvas_->FindNode(source);
    // A visible modal (the key settings) admits only its own descendants.
    const auto *category = ModalCategory();
    const auto *modal = category ? category->VisibleModal() : nullptr;
    bool admitted = modal == nullptr;
    if (!node)
        return false;
    for (; node; node = node->Parent())
    {
        if (!node->IsVisible() || !node->IsEnabled())
            return false;
        admitted |= modal && node == modal;
    }
    return admitted;
}

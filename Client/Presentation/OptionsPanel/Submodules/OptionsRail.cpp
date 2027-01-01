#include "OptionsPanelStyle.h"
#include "Presentation/OptionsPanel.h"
#include "Presentation/UiKit.h"
#include "Presentation/SkinVisualComponent.h"
#include "Contract/ContractFailure.h"
#include <algorithm>
#include <cmath>

using namespace PhantomCore;

using namespace options_ui;
namespace
{
    constexpr Color Transparent{1, 1, 1, 0};
    constexpr auto RailHover = ui_colors::Faded(ui_colors::White, .07F), RailOn = ui_colors::Faded(ui_colors::White, .11F);
    // A rail click scrolls a section's top to the body's top; the spy uses the same margin.
    constexpr float SectionSpyMargin = 24;
    // The body counts as scrolled to its end this far before it.
    constexpr float EndTolerance = 2;
} // namespace

void OptionsPanel::CreateRail()
{
    rail_ = CreatePanel(*panel_, TopLeft({0, 0, RailWidth, PanelHeight}, PanelHeight), "Options.Rail");
    rail_->SetZIndex(30);
    SetPanelColor(*rail_, RailColor);
    BindPart(*rail_, "Rail");
    rail_->AddComponent<RectangleCollider2DComponent>();
    auto &receiver = rail_->AddComponent<PointerReceiverComponent>(
        [this](Visual2DNode &, const PointerEvent &event, std::vector<Action> &)
        { railStayed_ = railStayed_ || event.Type() == PointerEventType::Dwell; });
    receiver.SetDwellSeconds(ui_dwell::RailExpandSeconds);
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        auto &section = sections_[i];
        const float top = RailButtonTop + RailButtonHeight * static_cast<float>(i);
        // Buttons keep the expanded width; the rail's clip shows only the icon column while collapsed.
        section.railButton = CreateButton(*rail_, TopLeft({0, top, RailExpandedWidth, RailButtonHeight}, PanelHeight),
                                           L"", "Options.Rail." + section.title.name);
        SetColors(*section.railButton, Transparent, RailHover, RailOn, Transparent);
        BindPart(*section.railButton, "RailButton");
        auto &marker = CreateSprite(*section.railButton, TopLeft({0, 0, 4, RailButtonHeight}, RailButtonHeight), {},
                                    "Marker");
        SetPanelColor(marker, ui_colors::theme::Sun);
        section.railIcon = CreateIcon(*section.railButton, {20, (RailButtonHeight - RailIconSize) * 0.5F,
                                                             RailIconSize, RailIconSize},
                                       section.title.iconKey, RailIdleColor, "Icon");
        section.railLabel = CreateCaption(theme_->Fonts(), *section.railButton, {62, 0, RailExpandedWidth - 74,
                                                                                 RailButtonHeight}, 15,
                                           800, ui_colors::White, "Label");
    }
    ApplyRailWidth();
}

void OptionsPanel::LayoutSections()
{
    // Each section is its header and its groups' fields, which say their own heights.
    float top = 0;
    for (auto &section : sections_)
    {
        float height = SectionPaddingTop + SectionHeaderHeight + SectionPaddingBottom;
        for (const auto &group : GroupsOf(section))
            for (const float field : group->FieldHeights())
                height += field;
        section.top = top;
        section.height = height;
        top += height;
    }
    contentHeight_ = top;
}

std::span<const std::unique_ptr<OptionsGroup>> OptionsPanel::GroupsOf(const Section &section) const noexcept
{
    return std::span(groups_).subspan(section.firstGroup, section.groupCount);
}

void OptionsPanel::CreateSections()
{
    LayoutSections();
    content_->SetSize({BodyWidth, contentHeight_});
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        CreateSectionHeader(i);
        layoutCursor_ = sections_[i].top + SectionPaddingTop + SectionHeaderHeight;
        for (const auto &group : GroupsOf(sections_[i]))
            group->Create();
        const float end = layoutCursor_ + SectionPaddingBottom;
        if (std::abs(end - (sections_[i].top + sections_[i].height)) > 0.5F)
            FailContract("Options section fields must match the section layout."); // a table that does not match its fields
    }
    UpdateContentLayout();
}

void OptionsPanel::FieldHeightsChanged()
{
    const auto before = sections_;
    const float height = contentHeight_;
    LayoutSections();
    const float grown = contentHeight_ - height;
    if (grown == 0.0F)
        return;
    // Nodes are placed from the body's bottom, so what lies below the section that grew stays as it is and the rest,
    // that section's own fields too, moves up with the body's top.
    std::size_t changed = 0;
    while (changed + 1 < sections_.size() && sections_[changed].height == before[changed].height)
        ++changed;
    const float below = height - before[changed].top - before[changed].height;
    for (const auto &child : content_->Children())
    {
        auto bounds = child->Bounds();
        if (bounds.y < below)
            continue;
        bounds.y += grown;
        child->SetBounds(bounds);
    }
    UpdateContentLayout();
    hitTestDirty_ = true;
}

void OptionsPanel::CreateSectionHeader(const std::size_t index)
{
    auto &section = sections_[index];
    const float top = section.top;
    if (index > 0)
    {
        section.rule = CreateSprite(*content_, TopLeft({ContentLeft, top, FieldWidth, 1}, contentHeight_), {},
                                     "Options.Section." + section.title.name + ".Rule");
        SetPanelColor(*section.rule, ui_colors::theme::Rule);
    }
    const float headerTop = top + SectionPaddingTop;
    section.headerIcon = CreateIcon(*content_, {ContentLeft, headerTop + 2, 22, 22}, section.title.iconKey,
                                     ui_colors::theme::Brand, "Options.Section." + section.title.name + ".Icon");
    section.headerLabel = CreateCaption(theme_->Fonts(), *content_, {ContentLeft + 32, headerTop, FieldWidth - 32,
                                                                     SectionHeaderHeight},
                                         20, 900, HeadingColor,
                                         "Options.Section." + section.title.name);
}

float OptionsPanel::NextField(const float controlHeight)
{
    const float top = layoutCursor_ + FieldGap;
    layoutCursor_ += FieldHeight(controlHeight);
    return top;
}

float OptionsPanel::NextBareField(const float controlHeight)
{
    const float top = layoutCursor_ + FieldGap;
    layoutCursor_ += BareFieldHeight(controlHeight);
    return top;
}

float OptionsPanel::NextInlineRows(const std::size_t rows)
{
    return NextBareField(InlineRowHeight * static_cast<float>(rows));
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
        ui_node::Require<TextVisualComponent>(*section.railLabel).SetTextColor(colour);
    }
}

void OptionsPanel::UpdateRailExpansion()
{
    if (!railPointerInside_ || ModalGroup() != nullptr)
        railStayed_ = false;
    const bool expand = targetOpen_ && railStayed_;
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

void OptionsPanel::SpySection()
{
    if (heldSection_)
    {
        activeSection_ = *heldSection_;
        return;
    }
    // The last section the body has come to is lit.
    const float offset = View().Offset();
    std::size_t current = 0;
    for (std::size_t i = 0; i < sections_.size(); ++i)
        if (ReachedSection(i, offset))
            current = i;
    activeSection_ = current;
}

// A section is reached when its top hangs at the body's top. One so near the end that its top never gets there (the last
// one, and any short ones before it) is reached when all of it shows, which for the last one is the very bottom.
bool OptionsPanel::ReachedSection(const std::size_t index, const float offset) const
{
    const auto &section = sections_[index];
    if (section.top <= offset + SectionSpyMargin)
        return true;
    const float maximum = View().MaximumOffset() - EndTolerance;
    const bool hangs = section.top <= maximum + SectionSpyMargin;
    return maximum > 0.0F && !hangs && section.top + section.height <= offset + EndTolerance + viewportHeight_;
}

std::vector<PhantomCore::Visual2DNode *> OptionsPanel::Combos() const
{
    std::vector<PhantomCore::Visual2DNode *> combos;
    for (const auto &group : groups_)
        group->AppendCombos(combos);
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
    const auto *group = ModalGroup();
    const auto *modal = group ? group->VisibleModal() : nullptr;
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

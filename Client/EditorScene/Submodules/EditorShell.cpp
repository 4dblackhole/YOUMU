#include "EditorShell.h"
#include "EditorLayout.h"
#include "EditorSupport.h"
#include "EditorValueParsing.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiKit.h"
#include "Texts/EditorScene/EditorTexts.h"
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <format>
#include <utility>

using namespace PhantomCore;
namespace layout = editor_layout;

namespace
{
    namespace theme = ui_colors::theme;
    constexpr std::int32_t ShellZ = 3;
    constexpr float HalfHeight = layout::Height * .5F, LineShare = 1.36F;
    constexpr Color TabBarFill{1, 1, 1, .55F}, FooterFill{1, 1, 1, .7F}, TimeFill{1, 1, 1, .74F};
    constexpr Color TimeUnderline = ui_colors::Rgb(0xB5CFF5);
    constexpr float RuleThickness = 1, TimeUnderlineHeight = 2, TabTop = 4, TabHeight = 40;
    constexpr float StatusGap = 24, StatusSize = 13, LengthSize = 14, LengthRoom = 4, Gap = 12;
    constexpr std::uint16_t StatusWeight = 600, LengthWeight = 700;
    // The time field sits inside its box, inset from the underline.
    constexpr float FieldInsetX = 6, FieldInsetY = 4;
    // The timeline's thumb travels between these insets of the drawn track.
    constexpr float TimelineInset = 4, MinimumTimeline = 40;
    constexpr double RateUnit = 1, RateTolerance = 1e-9;

    [[nodiscard]] std::wstring TimeLabel(const double milliseconds)
    {
        const auto rounded = static_cast<std::int64_t>(std::llround(milliseconds));
        const auto absolute = rounded < 0 ? -rounded : rounded;
        return std::format(L"{}{}:{:02}.{:03}", rounded < 0 ? L"−" : L"", absolute / 60'000, absolute / 1000 % 60,
                           absolute % 1000);
    }

    // rect from the top-left of a parent height high to the parent's own Y-up coordinates.
    [[nodiscard]] Rect Within(const Rect rect, const float height) noexcept
    {
        return {rect.x, height - rect.y - rect.height, rect.width, rect.height};
    }

    // A line of text centred in rect (frame coordinates from the top-left of a parent height high).
    [[nodiscard]] Rect Line(const Rect rect, const float size, const float height) noexcept
    {
        const float line = size * LineShare;
        return Within({rect.x, rect.y + (rect.height - line) * .5F, rect.width, line}, height);
    }

    void Style(const UiFonts &fonts, Visual2DNode &node, std::wstring text, const float size, const std::uint16_t weight,
               const Color color, const TextAlignment alignment, const bool number = false)
    {
        auto &label = *node.GetComponent<TextVisualComponent>();
        if (number)
        {
            auto face = fonts.Number(weight);
            label.SetFont(std::move(face.font));
            label.SetFontWeight(face.weight);
        }
        else
        {
            label.SetFont(fonts.Text(text));
            label.SetFontWeight(weight);
        }
        label.SetFontSize(size);
        label.SetTextColor(color);
        label.SetHorizontalAlignment(alignment);
        if (label.Text() != text)
            label.SetText(std::move(text));
    }

    [[nodiscard]] bool Inside(const Visual2DNode &node, const Visual2DNode *root) noexcept
    {
        for (const Visual2DNode *at = &node; at != nullptr; at = at->Parent())
        {
            if (at == root)
                return true;
        }
        return false;
    }
} // namespace

EditorShell::EditorShell(const UiTheme &theme) noexcept
    : theme_(theme), menus_(theme),
      watches_{EditorRevisionWatch{EditorChange::Document, EditorChange::Layout}, EditorRevisionWatch{EditorChange::Layout},
               EditorRevisionWatch{EditorChange::Status, EditorChange::Layout}, EditorRevisionWatch{EditorChange::Layout},
               EditorRevisionWatch{EditorChange::Transport},
               EditorRevisionWatch{EditorChange::Time, EditorChange::Transport},
               EditorRevisionWatch{EditorChange::Document}}
{
}

void EditorShell::Initialize(Visual2DCanvas &canvas, Visual2DNode &frame, TextCatalog &texts,
                             const std::array<std::string_view, EditorTabCount> tabKeys, EditorShellCommands commands)
{
    texts_ = &texts;
    tabKeys_ = tabKeys;
    frame_ = &frame;
    menus_.Initialize(canvas, frame, texts);
    const auto &looks = theme_.Editor();

    tabBar_ = &CreatePanel(frame, {}, "Editor.TabBar");
    tabBar_->SetZIndex(ShellZ);
    tabBar_->GetComponent<SpriteVisualComponent>()->SetTint(TabBarFill);
    tabRule_ = &CreatePanel(*tabBar_, {}, "Editor.TabBar.Rule");
    tabRule_->GetComponent<SpriteVisualComponent>()->SetTint(theme::RuleStrong);
    tabs_ = &ui_kit::Tabs(looks.tabs, *tabBar_, layout::TabGap, "Editor.Tabs");
    status_ = &CreateLabel(*tabBar_, {}, L"", "Editor.Status");

    footerNode_ = &CreatePanel(frame, {0, 0, layout::BaseWidth, layout::FooterHeight}, "Editor.Footer");
    footerNode_->SetZIndex(ShellZ);
    footerNode_->GetComponent<SpriteVisualComponent>()->SetTint(FooterFill);
    footerRule_ = &CreatePanel(*footerNode_, {}, "Editor.Footer.Rule");
    footerRule_->GetComponent<SpriteVisualComponent>()->SetTint(theme::RuleStrong);
    timeBox_ = &CreatePanel(*footerNode_, {}, "Editor.Time.Box");
    timeBox_->GetComponent<SpriteVisualComponent>()->SetTint(TimeFill);
    timeLine_ = &CreatePanel(*footerNode_, {}, "Editor.Time.Underline");
    timeLine_->GetComponent<SpriteVisualComponent>()->SetTint(TimeUnderline);
    rateFrame_ = &CreatePanel(*footerNode_, {}, "Editor.Rate.Frame");
    rateFrame_->GetComponent<SpriteVisualComponent>()->SetTint(theme::RuleStrong);
    timeline_ = &ui_kit::Slider(looks.timeline, *footerNode_, {}, {0, 1, 0}, 0, 0, "Editor timeline");
    length_ = &CreateLabel(*footerNode_, {}, L"", "Editor.Length");

    footer_.emplace(theme_, *footerNode_);
    EditorForm &footer = *footer_;
    controls_.back = footer.Button({}, L"", looks.back, std::move(commands.back));
    controls_.save = footer.Button({}, L"", looks.save, std::move(commands.save));
    controls_.play = footer.Button({}, L"", looks.play, std::move(commands.playPause));
    controls_.slower = footer.Button({}, L"−", looks.rateStep, std::move(commands.slower));
    controls_.rate = footer.Button({}, L"", looks.rate, std::move(commands.resetRate));
    controls_.faster = footer.Button({}, L"+", looks.rateStep, std::move(commands.faster));
    controls_.time = footer.Field({}, L"", true, [](const EditorActionContext &context, const std::string &typed)
                                                       -> std::optional<std::string> {
        const auto milliseconds = ParseNumber(typed);
        if (const auto *rejected = std::get_if<std::string>(&milliseconds))
            return *rejected;
        if (auto refused = context.state.Seek(std::get<double>(milliseconds)))
            return std::move(refused->message);
        return std::nullopt;
    });
    for (EditorRevisionWatch &watch : watches_)
        watch.Forget();
    PlaceBars();
}

void EditorShell::Shutdown() noexcept
{
    menus_.Shutdown();
    if (frame_ != nullptr)
    {
        footer_.reset();
        for (Visual2DNode *bar : {tabBar_, footerNode_})
        {
            if (bar != nullptr)
                static_cast<void>(frame_->RemoveChild(bar->Id()));
        }
    }
    footer_.reset();
    texts_ = nullptr;
    frame_ = tabBar_ = tabRule_ = tabs_ = status_ = nullptr;
    footerNode_ = footerRule_ = timeBox_ = timeLine_ = rateFrame_ = timeline_ = length_ = nullptr;
}

void EditorShell::Resize(const float frameWidth, const float scale)
{
    width_ = frameWidth;
    scale_ = scale;
    menus_.Resize(frameWidth, scale);
    PlaceBars();
}

void EditorShell::PlaceBars()
{
    if (tabBar_ == nullptr)
        return;
    tabBar_->SetBounds({-width_ * .5F, HalfHeight - layout::TabsTop - layout::TabsHeight, width_, layout::TabsHeight});
    tabRule_->SetBounds({0, 0, width_, RuleThickness});
    footerNode_->SetBounds({-width_ * .5F, -HalfHeight, width_, layout::FooterHeight});
    footerRule_->SetBounds({0, layout::FooterHeight - RuleThickness, width_, RuleThickness});
    // Everything placed by the frame's width shows again.
    for (EditorRevisionWatch &watch : watches_)
        watch.Forget();
}

std::size_t EditorShell::Redraws(const Part part) const noexcept
{
    return redraws_[static_cast<std::size_t>(part)];
}

bool EditorShell::Moved(const Part part, const EditorWorkspace &state)
{
    const auto index = static_cast<std::size_t>(part);
    if (!watches_[index].Moved(state.Revisions(), texts_->Revision(), width_))
        return false;
    ++redraws_[index];
    return true;
}

void EditorShell::Refresh(const EditorWorkspace &state)
{
    if (tabBar_ == nullptr)
        return;
    if (Moved(Part::Menu, state))
        ShowMenu(state);
    if (Moved(Part::Tabs, state))
        ShowTabs(state);
    if (Moved(Part::Status, state))
        ShowStatus(state);
    if (Moved(Part::Captions, state))
        ShowCaptions(state);
    if (Moved(Part::Range, state))
        ShowRange(state);
    if (Moved(Part::Transport, state))
        ShowTransport(state);
    if (Moved(Part::Time, state))
        ShowTime(state);
}

void EditorShell::ShowMenu(const EditorWorkspace &state)
{
    const auto &request = state.Request();
    const auto header = state.Document().Header();
    std::wstring mode = editor_ui::Wide(header.Mode());
    std::ranges::transform(mode, mode.begin(), [](const wchar_t c) { return static_cast<wchar_t>(std::towupper(c)); });
    const std::wstring title =
        request.songTitle.empty() ? state.Document().SourcePath().stem().wstring() : request.songTitle;
    menus_.Show({title, request.songArtist, editor_ui::Wide(header.Name()), std::move(mode), !state.Creating()},
                state.Document().Dirty());
}

void EditorShell::ShowTabs(const EditorWorkspace &state)
{
    std::vector<Tab> tabs;
    float width = 0;
    for (std::size_t index = 0; index < tabKeys_.size(); ++index)
    {
        const auto tab = static_cast<EditorTab>(index);
        std::wstring caption(texts_->Get(tabKeys_[index]));
        const float tabWidth = editor_ui::EstimateTextWidth(caption, theme_.Editor().tabs.text.size) + 2;
        width += tabWidth + (index > 0 ? layout::TabGap : 0);
        // A new difficulty opens only the tabs it can be made in until Create.
        tabs.push_back({std::move(caption), tabWidth, !state.Creating() || OpensWhileCreating(tab)});
    }
    tabsRight_ = layout::TabsLeft + width;
    tabs_->SetBounds(Within({layout::TabsLeft, TabTop, width, TabHeight}, layout::TabsHeight));
    auto &group = ui_kit::TabsOf(*tabs_);
    group.SetTabs(std::move(tabs));
    group.SetChosen(static_cast<std::size_t>(state.Tab()));
}

void EditorShell::ShowStatus(const EditorWorkspace &state)
{
    // Status and the last saved file read at the right end of the tab bar.
    const auto savedPath = state.SavedPath().wstring();
    const bool saved = state.Status().empty() && !savedPath.empty();
    std::wstring text = saved ? texts_->Format("Editor.savedFormat", savedPath) : editor_ui::Wide(state.Status());
    const float left = tabsRight_ + StatusGap;
    status_->SetBounds(Line({left, 0, std::max(0.0F, width_ - left - StatusGap), layout::TabsHeight}, StatusSize,
                            layout::TabsHeight));
    Style(theme_.Fonts(), *status_, std::move(text), StatusSize, StatusWeight, saved ? theme::Caption : theme::Danger,
          TextAlignment::Trailing);
}

void EditorShell::ShowCaptions(const EditorWorkspace &state)
{
    const EditorTextSet texts = Editor(*texts_);
    footer_->SetText(controls_.back, std::wstring(texts_->Get("Editor.back")));
    footer_->SetText(controls_.save, std::wstring(state.Creating() ? texts_->Get("Editor.create") : texts.save));
}

void EditorShell::ShowRange(const EditorWorkspace &state)
{
    range_ = state.TimelineRangeMilliseconds();
    const std::wstring length = TimeLabel(range_.second);
    const float lengthWidth = editor_ui::EstimateTextWidth(length, LengthSize) + LengthRoom;
    Style(theme_.Fonts(), *length_, length, LengthSize, LengthWeight, theme::Caption, TextAlignment::Leading, true);

    // Back, the transport between, Save; the timeline takes what the transport leaves.
    const float height = layout::FooterHeight, middle = height * .5F;
    const Rect back{0, 0, layout::BackWidth, height};
    const Rect save{width_ - layout::SaveWidth, 0, layout::SaveWidth, height};
    const float areaLeft = layout::BackWidth + Gap, areaRight = save.x - 2 * Gap;
    const Rect play{areaLeft, middle - layout::PlaySize * .5F, layout::PlaySize, layout::PlaySize};
    const float controlTop = middle - layout::ControlHeight * .5F;
    const Rect time{play.x + play.width + Gap, controlTop, layout::TimeWidth, layout::ControlHeight};
    const float rateX = time.x + time.width + Gap;
    const float rateWidth = layout::RateStepWidth * 2 + layout::RateValueWidth;
    const float timelineX = rateX + rateWidth + Gap;
    const float timelineRight = areaRight - lengthWidth - Gap;
    const float timelineWidth = std::max(MinimumTimeline, timelineRight - timelineX);
    EditorForm &footer = *footer_;
    footer.Place(controls_.back, back);
    footer.Place(controls_.save, save);
    footer.Place(controls_.play, play);
    timeBox_->SetBounds(Within(time, height));
    timeLine_->SetBounds(Within({time.x, time.y + time.height - TimeUnderlineHeight, time.width, TimeUnderlineHeight},
                                height));
    footer.Place(controls_.time, {time.x + FieldInsetX, time.y + FieldInsetY, time.width - FieldInsetX * 2,
                                  time.height - FieldInsetY * 2});
    rateFrame_->SetBounds(Within({rateX - RuleThickness, controlTop - RuleThickness, rateWidth + RuleThickness * 2,
                                  layout::ControlHeight + RuleThickness * 2},
                                 height));
    footer.Place(controls_.slower, {rateX, controlTop, layout::RateStepWidth, layout::ControlHeight});
    footer.Place(controls_.rate, {rateX + layout::RateStepWidth, controlTop, layout::RateValueWidth, layout::ControlHeight});
    footer.Place(controls_.faster, {rateX + layout::RateStepWidth + layout::RateValueWidth, controlTop,
                                    layout::RateStepWidth, layout::ControlHeight});
    timeline_->SetBounds(Within({timelineX + TimelineInset, middle - layout::TimelineHeight * .5F,
                                 timelineWidth - TimelineInset * 2, layout::TimelineHeight},
                                height));
    length_->SetBounds(Line({timelineX + timelineWidth + Gap, 0, lengthWidth, height}, LengthSize, height));
}

void EditorShell::ShowTransport(const EditorWorkspace &state)
{
    const auto &looks = theme_.Editor();
    EditorForm &footer = *footer_;
    footer.SetLook(controls_.play, state.Playing() ? looks.pause : looks.play);
    const bool changed = std::abs(state.PlaybackRate() - RateUnit) > RateTolerance;
    footer.SetLook(controls_.rate, changed ? looks.changedRate : looks.rate);
    footer.SetText(controls_.rate, std::format(L"{:.2f}x", state.PlaybackRate()));
    // While playing the field shows the running time and takes no typing.
    footer.SetEnabled(controls_.time, !state.Playing());
}

void EditorShell::ShowTime(const EditorWorkspace &state)
{
    const double now = state.TimeMilliseconds();
    footer_->SetText(controls_.time, state.Playing() ? TimeLabel(now) : std::format(L"{:g}", now));
    const auto [begin, end] = range_;
    const double fraction = end > begin ? std::clamp((now - begin) / (end - begin), 0.0, 1.0) : 0.0;
    ui_kit::SliderOf(*timeline_).SetValue(static_cast<float>(fraction));
}

EditorShell::Answer EditorShell::Handle(const Action &action, const EditorActionContext &context)
{
    if (tabBar_ == nullptr)
        return {};
    if (const auto menu = menus_.Handle(action); menu.handled)
        return {true, menu.action, {}};
    if (action.source == tabs_->Id())
    {
        if (const auto chosen = action.SelectedIndex(); chosen.has_value() && *chosen < EditorTabCount)
            context.state.SelectTab(static_cast<EditorTab>(*chosen));
        return {true, {}, {}};
    }
    if (action.source == timeline_->Id())
    {
        // Dragging seeks at every change, as a press on the track does.
        if (action.Type() == ActionType::ValueChanged)
        {
            const auto [begin, end] = context.state.TimelineRangeMilliseconds();
            const double value = ui_kit::SliderOf(*timeline_).Value();
            context.state.ReportRefusal(context.state.Seek(std::round(std::lerp(begin, end, value))));
        }
        return {true, {}, {}};
    }
    const auto answer = footer_->Handle(action, context);
    return {answer.handled, {}, answer.refused};
}

std::optional<std::string> EditorShell::Update(const EditorActionContext &context)
{
    return footer_.has_value() ? footer_->Update(context) : std::nullopt;
}

bool EditorShell::Editing() const
{
    return footer_.has_value() && footer_->Editing();
}

bool EditorShell::Contains(const Visual2DNode &node) const noexcept
{
    const bool bars = Inside(node, tabBar_) || Inside(node, footerNode_);
    return bars || menus_.Contains(node);
}

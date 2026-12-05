#include "EditorShell.h"
#include "EditorLayout.h"
#include "EditorNodes.h"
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
    constexpr std::int32_t ShellZ = 3;
    constexpr float HalfHeight = layout::Height * .5F, LineShare = 1.36F;
    constexpr float RuleThickness = 1, TimeUnderlineHeight = 2, TabTop = 4, TabHeight = 40;
    constexpr float StatusGap = 24, LengthRoom = 4, Gap = 12;
    // The time field sits inside its box, inset from the underline.
    constexpr float FieldInsetX = 6, FieldInsetY = 4;
    // The timeline's thumb travels between these insets of the drawn track.
    constexpr float TimelineInset = 4, MinimumTimeline = 40;
    constexpr double RateUnit = 1, RateTolerance = 1e-9;
    // Under a dialog the covers stand above the bars' controls.
    constexpr std::int32_t CoverZ = 10;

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

    // A panel over a bar that dims it and takes its presses.
    [[nodiscard]] Visual2DNode &Cover(Visual2DNode &bar, std::string name)
    {
        auto &cover = CreatePanel(bar, {}, std::move(name));
        cover.AddComponent<RectangleCollider2DComponent>();
        cover.AddComponent<PointerReceiverComponent>();
        cover.SetZIndex(CoverZ);
        cover.SetVisible(false);
        return cover;
    }

    void Tint(Visual2DNode &node, const Color colour)
    {
        node.GetComponent<SpriteVisualComponent>()->SetTint(colour);
    }
} // namespace

EditorShell::EditorShell(const UiTheme &theme) noexcept
    : theme_(theme), menus_(theme),
      watches_{EditorRevisionWatch{EditorChange::Document, EditorChange::Layout}, EditorRevisionWatch{EditorChange::Layout},
               EditorRevisionWatch{EditorChange::Status, EditorChange::Layout},
               EditorRevisionWatch{EditorChange::Layout, EditorChange::Document}, EditorRevisionWatch{EditorChange::Transport},
               EditorRevisionWatch{EditorChange::Time, EditorChange::Transport, EditorChange::Document, EditorChange::Timeline},
               EditorRevisionWatch{EditorChange::Document, EditorChange::Timeline}}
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
    tabRule_ = &CreatePanel(*tabBar_, {}, "Editor.TabBar.Rule");
    tabs_ = &ui_kit::Tabs(looks.tabs, *tabBar_, layout::TabGap, "Editor.Tabs");
    status_ = &CreateLabel(*tabBar_, {}, L"", "Editor.Status");
    tabCover_ = &Cover(*tabBar_, "Editor.TabBar.Cover");

    footerNode_ = &CreatePanel(frame, {0, 0, layout::BaseWidth, layout::FooterHeight}, "Editor.Footer");
    footerNode_->SetZIndex(ShellZ);
    footerRule_ = &CreatePanel(*footerNode_, {}, "Editor.Footer.Rule");
    timeBox_ = &CreatePanel(*footerNode_, {}, "Editor.Time.Box");
    timeLine_ = &CreatePanel(*footerNode_, {}, "Editor.Time.Underline");
    rateFrame_ = &CreatePanel(*footerNode_, {}, "Editor.Rate.Frame");
    timeline_ = &ui_kit::Slider(looks.timeline, *footerNode_, {}, {0, 1, 0}, 0, 0, "Editor timeline");
    length_ = &CreateLabel(*footerNode_, {}, L"", "Editor.Length");
    footerCover_ = &Cover(*footerNode_, "Editor.Footer.Cover");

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
    Restyle();
    PlaceBars();
}

void EditorShell::Restyle()
{
    const auto &looks = theme_.Editor();
    themeRevision_ = theme_.Revision();
    Tint(*tabBar_, looks.tabBar);
    Tint(*footerNode_, looks.footer);
    for (Visual2DNode *rule : {tabRule_, footerRule_, rateFrame_})
        Tint(*rule, looks.rule);
    Tint(*timeBox_, looks.fieldFill);
    Tint(*timeLine_, looks.fieldUnderline);
    for (Visual2DNode *cover : {tabCover_, footerCover_})
        Tint(*cover, looks.cover);
    TabStyle tabs = looks.tabs;
    tabs.gap = layout::TabGap;
    ui_kit::TabsOf(*tabs_).SetStyle(std::move(tabs));
    ui_kit::SliderOf(*timeline_).SetStyle(looks.timeline);
    footer_->SetLook(controls_.back, looks.back);
    footer_->SetLook(controls_.save, looks.save);
    menus_.Restyle();
    // Every part shows again in the new looks (play and pause, the rate's).
    for (EditorRevisionWatch &watch : watches_)
        watch.Forget();
}

void EditorShell::SetCovered(const bool covered)
{
    if (tabBar_ == nullptr || covered == covered_)
        return;
    covered_ = covered;
    tabCover_->SetVisible(covered);
    footerCover_->SetVisible(covered);
    menus_.SetCovered(covered);
    // The time field takes no typing under a dialog.
    watches_[static_cast<std::size_t>(Part::Transport)].Forget();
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
    frame_ = tabBar_ = tabRule_ = tabs_ = status_ = tabCover_ = nullptr;
    footerNode_ = footerRule_ = timeBox_ = timeLine_ = rateFrame_ = timeline_ = length_ = footerCover_ = nullptr;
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
    tabCover_->SetBounds({0, 0, width_, layout::TabsHeight});
    footerNode_->SetBounds({-width_ * .5F, -HalfHeight, width_, layout::FooterHeight});
    footerRule_->SetBounds({0, layout::FooterHeight - RuleThickness, width_, RuleThickness});
    footerCover_->SetBounds({0, 0, width_, layout::FooterHeight});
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
    // A skin change while the editor lives: every part takes the theme's new looks.
    if (theme_.Revision() != themeRevision_)
        Restyle();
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
    const auto &looks = theme_.Editor();
    ControlTextStyle look = looks.status;
    if (!saved)
        look.color = looks.statusError;
    const float left = tabsRight_ + StatusGap;
    status_->SetBounds(Line({left, 0, std::max(0.0F, width_ - left - StatusGap), layout::TabsHeight}, look.size,
                            layout::TabsHeight));
    editor_nodes::ShowText(theme_.Fonts(), *status_, std::move(text), look, TextAlignment::Trailing);
}

void EditorShell::ShowCaptions(const EditorWorkspace &state)
{
    const EditorTextSet texts = Editor(*texts_);
    footer_->SetText(controls_.back, std::wstring(texts_->Get("Editor.back")));
    // Save marks unsaved changes; a new difficulty's is Create.
    const std::wstring_view save = state.Document().Dirty() ? texts.saveDirty : texts.save;
    footer_->SetText(controls_.save, std::wstring(state.Creating() ? texts_->Get("Editor.create") : save));
}

void EditorShell::ShowRange(const EditorWorkspace &state)
{
    range_ = state.TimelineRangeMilliseconds();
    const std::wstring length = TimeLabel(range_.second);
    const auto &lengthLook = theme_.Editor().length;
    const float lengthWidth = editor_ui::EstimateTextWidth(length, lengthLook.size) + LengthRoom;
    editor_nodes::ShowText(theme_.Fonts(), *length_, length, lengthLook, TextAlignment::Leading);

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
    length_->SetBounds(Line({timelineX + timelineWidth + Gap, 0, lengthWidth, height}, lengthLook.size, height));
}

void EditorShell::ShowTransport(const EditorWorkspace &state)
{
    const auto &looks = theme_.Editor();
    EditorForm &footer = *footer_;
    footer.SetLook(controls_.play, state.Playing() ? looks.pause : looks.play);
    const bool changed = std::abs(state.PlaybackRate() - RateUnit) > RateTolerance;
    footer.SetLook(controls_.rate, changed ? looks.changedRate : looks.rate);
    footer.SetText(controls_.rate, std::format(L"{:.2f}x", state.PlaybackRate()));
    // While playing the field shows the running time and takes no typing; under a dialog neither.
    footer.SetEnabled(controls_.time, !state.Playing() && !covered_);
}

void EditorShell::ShowTime(const EditorWorkspace &state)
{
    const double now = state.TimeMilliseconds();
    footer_->SetText(controls_.time, state.Playing() ? TimeLabel(now) : editor_nodes::NumberText(now));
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
    const bool bars = editor_nodes::IsWithin(node, tabBar_) || editor_nodes::IsWithin(node, footerNode_);
    return bars || menus_.Contains(node);
}

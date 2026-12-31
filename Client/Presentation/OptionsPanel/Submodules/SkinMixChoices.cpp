#include "SkinMixChoices.h"
#include "Presentation/UiModal.h"
#include "SkinMixStyle.h"

#include <algorithm>
#include <cmath>
#include <utility>

using namespace PhantomCore;

using namespace options_ui;
using namespace skin_mix_ui;

namespace
{
    constexpr float TitleHeight = 24, TitleSize = 17, TitleGap = 7, ListTop = 34, ListGap = 14;
    // A box of 16:9 with room around it: the skins' and the smaller ones of the places below.
    constexpr float CandidateRowHeight = 51, CandidateBoxWidth = 80, CandidateBoxHeight = 45;
    constexpr float PartRowHeight = 44, PartBoxWidth = 64, PartBoxHeight = 36;
    constexpr float BoxInset = 3, TextGap = 14, TextHeight = 20, CheckSize = 16;
    constexpr float ListWidth = 206, ListHeight = 34, RuleHeight = 1;
    // The places below keep at least this many rows when there are many skins.
    constexpr std::size_t LeastPartRows = 4;

    // The renderer measures a new text once it drew it; until then its width is estimated.
    [[nodiscard]] float WidthOf(Visual2DNode &label, const float size)
    {
        const auto &text = ui_node::TextOf(label);
        const auto measured = text.MeasuredSize();
        return std::ceil(measured ? measured->width : EstimateTextWidth(text.Text(), size));
    }
} // namespace

SkinMixChoices::SkinMixChoices(OptionsContext &context, const SkinMixModel &model, Visual2DNode &body)
    : context_(context), model_(model),
      titleAbove_(ui_modal::CreateText(context.Fonts(), body, "Options.SkinMix.TitleAbove", TitleSize, NameWeight,
                                       FollowColor)),
      title_(ui_modal::CreateText(context.Fonts(), body, "Options.SkinMix.Place", TitleSize, ChosenWeight, HeadingColor)),
      frame_(CreateSprite(body, {}, {}, "Options.SkinMix.ListFrame")),
      candidates_(context.Theme(), body, CandidateRowHeight, "Options.SkinMix.Skins",
                  [this](Visual2DNode &box) { return MakeCandidateRow(box); }),
      parts_(context.Theme(), body, PartRowHeight, "Options.SkinMix.Parts",
             [this](Visual2DNode &box) { return MakePartRow(box); }),
      sounds_(context.Audio())
{
    SetPanelColor(*frame_, ListColor);
}

SkinMixChoices::CandidateRow SkinMixChoices::MakeCandidateRow(Visual2DNode &box)
{
    const auto &fonts = context_->Fonts();
    constexpr float TextLeft = BoxInset + CandidateBoxWidth + TextGap, TextTop = (CandidateRowHeight - TextHeight) / 2;
    const float right = box.NodeSize().width;
    CandidateRow row{.box = box,
                     .sample = SkinMixSample(*context_, *model_, box,
                                             {BoxInset, BoxInset, CandidateBoxWidth, CandidateBoxHeight})};
    row.name = CreateCaption(fonts, box, {TextLeft, TextTop, 1, TextHeight}, NameSize, NameWeight, HeadingColor, "Name");
    row.follows = CreateCaption(fonts, box, {TextLeft, TextTop, 1, TextHeight}, NameSize, FollowWeight, FollowColor,
                                "Follows");
    row.check =
        context_->CreateIcon(box, Middle(right - RowPadding - 2 * CheckSize, CheckSize, CheckSize, CandidateRowHeight),
                             "Icons.check", ChosenColor, "Check");
    return row;
}

SkinMixChoices::PartRow SkinMixChoices::MakePartRow(Visual2DNode &box)
{
    constexpr float TextLeft = BoxInset + PartBoxWidth + TextGap, TextTop = (PartRowHeight - TextHeight) / 2;
    const float right = box.NodeSize().width - RowPadding;
    PartRow row{.box = box,
                .sample = SkinMixSample(*context_, *model_, box,
                                        Middle(BoxInset, PartBoxWidth, PartBoxHeight, PartRowHeight))};
    SetPanelColor(box, Transparent);
    row.name =
        CreateCaption(context_->Fonts(), box, {TextLeft, TextTop, right - ListWidth - TextGap - TextLeft, TextHeight},
                      NameSize, NameWeight, HeadingColor, "Name");
    row.list = ui_kit::Dropdown(context_->Theme().FormDropdown(), box,
                                Middle(right - ListWidth, ListWidth, ListHeight, PartRowHeight), {}, "List");
    ConfigureCombo(*row.list);
    AddFieldLine(box, *row.list, "ListLine");
    row.rule = CreateSprite(box, {0, 0, right, RuleHeight}, {}, "Rule");
    SetPanelColor(*row.rule, ui_colors::theme::Rule);
    return row;
}

void SkinMixChoices::SetBounds(const Rect bounds)
{
    bounds_ = bounds;
    LayoutLists();
}

void SkinMixChoices::LayoutLists()
{
    const float room = bounds_.height - ListTop;
    const float wanted = CandidateRowHeight * static_cast<float>(model_->Candidates().size());
    const std::size_t below = ChosenPlace().below.size();
    const float partsWanted = PartRowHeight * static_cast<float>(below);
    const float partsLeast = PartRowHeight * static_cast<float>(std::min(below, LeastPartRows));
    const float gap = below > 0 ? ListGap : 0;
    const float listHeight = std::min(wanted, room - gap - partsLeast);
    const Rect list{bounds_.x, bounds_.y + room - listHeight, bounds_.width, listHeight};
    frame_->SetBounds(list);
    candidates_.SetBounds(list);
    const float partsHeight = std::min(partsWanted, room - gap - listHeight);
    parts_.SetBounds({bounds_.x, list.y - gap - partsHeight, bounds_.width, partsHeight});
    parts_.Node().SetVisible(below > 0);
}

void SkinMixChoices::ShowPlace()
{
    shownSeconds_ = 0;
    sounds_.Stop();
    LayoutLists();
    const auto &choices = model_->Candidates();
    candidates_.SetCount(choices.size());
    parts_.SetCount(ChosenPlace().below.size());
    parts_.ScrollToStart();
    candidates_.ScrollToStart();
    const auto chosen = std::ranges::find(choices, model_->ChosenSkin(model_->ChosenPlace()));
    if (chosen != choices.end())
        candidates_.ScrollToShow(static_cast<std::size_t>(chosen - choices.begin()));
    ShowTitle();
}

void SkinMixChoices::ShowAgain()
{
    ShowTitle();
    candidates_.ShowAgain();
    parts_.ShowAgain();
}

void SkinMixChoices::ShowTitle()
{
    // "Taiko / Circle": the group above in a faint colour, but for the first groups.
    const auto above = ChosenPlace().above;
    const bool shown = above && model_->Place(*above).above;
    ui_modal::SetText(context_->Fonts(), *titleAbove_, shown ? model_->NameOf(*above) + L" /" : std::wstring{});
    ui_modal::SetText(context_->Fonts(), *title_, model_->NameOf(model_->ChosenPlace()));
    PlaceTitle();
}

void SkinMixChoices::PlaceTitle()
{
    const bool above = !ui_node::TextOf(*titleAbove_).Text().empty();
    const float used = above ? WidthOf(*titleAbove_, TitleSize) + TitleGap : 0;
    const float bottom = bounds_.y + bounds_.height - TitleHeight;
    titleAbove_->SetBounds({bounds_.x, bottom, bounds_.width, TitleHeight});
    title_->SetBounds({bounds_.x + used, bottom, bounds_.width - used, TitleHeight});
}

void SkinMixChoices::PlaceFollowed(const CandidateRow &row)
{
    const Rect name = row.name->Bounds();
    const float used = WidthOf(*row.name, NameSize) + TextGap;
    row.follows->SetBounds({name.x + used, name.y, std::max(1.0F, name.width - used), name.height});
}

void SkinMixChoices::ShowCandidate(CandidateRow &row, const std::size_t index)
{
    const auto &fonts = context_->Fonts();
    const auto place = model_->ChosenPlace();
    const auto &skin = model_->Candidates()[index];
    const bool chosen = skin == model_->ChosenSkin(place);
    const auto background = chosen ? RowChosen : Transparent;
    SetColors(*row.box, background, chosen ? RowChosen : RowHover, RowChosen, background);
    row.sample.Show(place, skin);
    const float left = row.name->Position().x;
    const float room = row.check->Position().x - left - TextGap;
    row.name->SetBounds({left, row.name->Position().y, room, row.name->NodeSize().height});
    ShowCut(fonts, *row.name, skin ? *skin : model_->SameAs(place));
    ui_node::TextOf(*row.name).SetTextColor(chosen ? ChosenColor : HeadingColor);
    row.check->SetVisible(chosen);
    row.follows->SetVisible(!skin);
    if (skin)
        return;
    PlaceFollowed(row);
    ShowCut(fonts, *row.follows, model_->FollowedSkin(place));
}

void SkinMixChoices::ShowPart(PartRow &row, const std::size_t place)
{
    const auto own = model_->ChosenSkin(place);
    const auto &skins = model_->Skins();
    row.sample.Show(place, own);
    ShowCut(context_->Fonts(), *row.name, model_->NameOf(place));
    std::vector<std::wstring> items{model_->SameAs(place)};
    items.insert(items.end(), skins.begin(), skins.end());
    auto &list = ui_kit::DropdownOf(*row.list);
    list.SetItems(std::move(items));
    const auto skin = own ? std::ranges::find(skins, *own) : skins.end();
    static_cast<void>(list.SetSelectedIndex(skin == skins.end() ? 0 : static_cast<std::size_t>(skin - skins.begin()) + 1));
    DropdownStyle look = context_->Theme().FormDropdown();
    look.value.weight = own ? ChosenWeight : FollowWeight;
    look.value.color = own ? ChosenColor : FollowColor;
    list.SetStyle(std::move(look));
}

void SkinMixChoices::Follow()
{
    const auto clear = [](auto &row) { row.sample.Clear(); };
    candidates_.Follow([this](CandidateRow &row, const std::size_t index) { ShowCandidate(row, index); }, clear);
    parts_.Follow([this](PartRow &row, const std::size_t index) { ShowPart(row, ChosenPlace().below[index]); }, clear);
}

void SkinMixChoices::FindFiles()
{
    bool found = false;
    ForEachSample([&found](SkinMixSample &sample) { found = found || sample.FindFiles(); });
}

void SkinMixChoices::Update(const double elapsedSeconds, const float pixelScale)
{
    FindFiles();
    sounds_.Update(elapsedSeconds);
    shownSeconds_ += elapsedSeconds;
    const auto step = static_cast<std::size_t>(shownSeconds_ / StepSeconds);
    ForEachSample([&](SkinMixSample &sample) { sample.Update(step, elapsedSeconds, pixelScale); });
    PlaceTitle();
    candidates_.ForEach(
        [](const CandidateRow &row, std::size_t)
        {
            if (row.follows->IsVisible())
                PlaceFollowed(row);
        });
}

void SkinMixChoices::Clear() noexcept
{
    sounds_.Stop();
    parts_.ForEach([](const PartRow &row, std::size_t) { ui_kit::DropdownOf(*row.list).Close(); });
    ForEachSample([](SkinMixSample &sample) { sample.Clear(); });
}

std::optional<SkinChoiceChange> SkinMixChoices::ChoiceOf(const Action &action)
{
    std::optional<SkinChoiceChange> choice;
    if (const auto selected = action.SelectedIndex())
        parts_.ForEach(
            [&](const PartRow &row, const std::size_t index)
            {
                // A part's list has "Same as" before the skins.
                if (row.list->Id() == action.source)
                    choice = model_->Choice(ChosenPlace().below[index],
                                            *selected == 0 ? std::nullopt : std::optional{model_->Skins()[*selected - 1]});
            });
    else if (action.Type() == ActionType::Clicked)
        candidates_.ForEach(
            [&](const CandidateRow &row, const std::size_t index)
            {
                if (row.box->Id() == action.source)
                    choice = model_->Choice(model_->ChosenPlace(), model_->Candidates()[index]);
            });
    return choice;
}

bool SkinMixChoices::PlaySounds(const NodeId node)
{
    const SkinMixSample *chosen = nullptr;
    ForEachSample(
        [&](const SkinMixSample &sample)
        {
            if (sample.IsPlayButton(node))
                chosen = &sample;
        });
    if (chosen == nullptr)
        return false;
    sounds_.Play(chosen->Sounds(), context_->Settings().Values().volumes.Effects());
    return true;
}

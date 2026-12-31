#include "SkinMixDialog.h"
#include "App/SkinTree.h"
#include "OptionsPanelStyle.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    constexpr float Width = 980, BodyHeight = 462;
    constexpr float TreeWidth = 404, ColumnGap = 20, RightLeft = TreeWidth + ColumnGap;
    // The tree: a line around it, and rows with a fold arrow, the name, a dot and the skin at the right end.
    constexpr float Line = 1, PlaceRowHeight = 26, Indent = 20, FoldSize = 24, FoldIcon = 13;
    constexpr float NameSize = 14, DotSize = 7, DotGap = 8, SkinWidth = 132, RowPadding = 12;
    constexpr float TitleHeight = 24, TitleSize = 17, TitleGap = 7, ListTop = 34, ListGap = 14;
    // A box of 16:9 with room around it: the skins' and the smaller ones of the places below.
    constexpr float CandidateRowHeight = 51, CandidateBoxWidth = 80, CandidateBoxHeight = 45;
    constexpr float PartRowHeight = 44, PartBoxWidth = 64, PartBoxHeight = 36;
    constexpr float BoxInset = 3, TextGap = 14, CheckSize = 16, ListWidth = 206, ListHeight = 34;
    // The places below keep at least this many rows when there are many skins.
    constexpr std::size_t LeastPartRows = 4;
    constexpr float PlaySize = 28, PlayIcon = 12;
    constexpr std::uint16_t ChosenWeight = 800, FollowWeight = 500, NameWeight = 700;

    constexpr auto ListColor = ui_colors::Rgb(0xFFFFFF, .8F), RowHover = ui_colors::Rgb(0xE9F1FD);
    constexpr auto RowChosen = ui_colors::Rgb(0xDCE9FB), Transparent = ui_colors::Rgb(0xFFFFFF, 0);
    constexpr auto FollowColor = ui_colors::Rgb(0x8093B0), ChosenColor = ui_colors::theme::BrandText;

    void ShowCut(const UiFonts &fonts, Visual2DNode &label, const std::wstring_view text, const float size)
    {
        SetCaption(fonts, label, ShortenText(text, size, label.NodeSize().width));
    }
    // A skin's name: strong where the place has one of its own, faint where it follows.
    void StyleSkin(Visual2DNode &label, const bool own, const Color ownColor)
    {
        auto &text = ui_node::TextOf(label);
        text.SetFontWeight(own ? ChosenWeight : FollowWeight);
        text.SetTextColor(own ? ownColor : FollowColor);
    }
    // The renderer measures a new text once it drew it; until then its width is estimated.
    [[nodiscard]] float WidthOf(Visual2DNode &label, const float size)
    {
        const auto &text = ui_node::TextOf(label);
        const auto measured = text.MeasuredSize();
        return std::ceil(measured ? measured->width : EstimateTextWidth(text.Text(), size));
    }
    [[nodiscard]] Rect Middle(const float left, const float width, const float height, const float rowHeight)
    {
        return {left, (rowHeight - height) / 2, width, height};
    }
} // namespace

SkinMixDialog::SkinMixDialog(OptionsContext &context)
    : context_(context), places_(context.Skin().Places()),
      modal_(context.Canvas(), context.Skin(), context.Theme(),
             {"Options.SkinMix", Width, true, false, Borrowed<ScreenVisual2DManager>(context.Visuals()), true}),
      treeFrame_(CreateSprite(modal_.Body(), {}, {}, "Options.SkinMix.TreeFrame")),
      titleAbove_(ui_modal::CreateText(context.Fonts(), modal_.Body(), "Options.SkinMix.TitleAbove", TitleSize, NameWeight,
                                       FollowColor)),
      title_(ui_modal::CreateText(context.Fonts(), modal_.Body(), "Options.SkinMix.Place", TitleSize, ChosenWeight,
                                  HeadingColor)),
      listFrame_(CreateSprite(modal_.Body(), {}, {}, "Options.SkinMix.ListFrame")),
      tree_(context.Theme(), modal_.Body(), PlaceRowHeight, "Options.SkinMix.Places",
            [this](Visual2DNode &box) { return MakePlaceRow(box); }),
      candidates_(context.Theme(), modal_.Body(), CandidateRowHeight, "Options.SkinMix.Skins",
                  [this](Visual2DNode &box) { return MakeCandidateRow(box); }),
      parts_(context.Theme(), modal_.Body(), PartRowHeight, "Options.SkinMix.Parts",
             [this](Visual2DNode &box) { return MakePartRow(box); }),
      open_(places_.All().size()), sounds_(context.Audio())
{
    SetPanelColor(*treeFrame_, ListColor);
    SetPanelColor(*listFrame_, ListColor);
    AddOutline(*treeFrame_);
    // The groups show; the single elements of the lowest groups stay folded.
    for (std::size_t index = 0; index < open_.size(); ++index)
        open_[index] = std::ranges::any_of(Place(index).below,
                                           [this](const std::size_t below) { return !Place(below).IsLeaf(); });
}

SkinMixDialog::PlaceRow SkinMixDialog::MakePlaceRow(Visual2DNode &box)
{
    const auto &fonts = context_.Fonts();
    PlaceRow row;
    row.box = box;
    row.fold = ui_kit::Button(context_.Theme().GhostButton(), box, {0, 1, FoldSize, FoldSize}, L"", "Fold");
    row.foldIcon = context_.CreateIcon(*row.fold, Middle((FoldSize - FoldIcon) / 2, FoldIcon, FoldIcon, FoldSize),
                                       "Icons.chev-down", ui_colors::theme::Caption, "Icon");
    row.name = CreateCaption(fonts, box, {0, 4, 1, 18}, NameSize, NameWeight, HeadingColor, "Name");
    row.dot = CreateSprite(box, {0, 0, DotSize, DotSize}, {}, "Dot");
    SetPanelColor(*row.dot, ui_colors::theme::Sun);
    ui_node::Require<SpriteVisualComponent>(*row.dot).SetCornerRadius(DotSize / 2);
    row.skin = CreateCaption(fonts, box, {box.NodeSize().width - SkinWidth - RowPadding, 4, SkinWidth, 18}, NameSize,
                             FollowWeight, FollowColor, "Skin");
    ui_node::TextOf(*row.skin).SetHorizontalAlignment(TextAlignment::Trailing);
    return row;
}

SkinMixDialog::Sample SkinMixDialog::MakeSample(Visual2DNode &box, const Rect bounds)
{
    Sample sample{.cell = SkinPreviewCell(context_.Visuals(), context_.Skin(), box, bounds, "Pictures")};
    const Rect button{bounds.x + (bounds.width - PlaySize) / 2, bounds.y + (bounds.height - PlaySize) / 2, PlaySize, PlaySize};
    sample.play = ui_kit::Button(context_.Theme().GhostButton(), box, button, L"", "Play");
    SetColors(*sample.play, ui_colors::theme::Brand, ui_colors::theme::BrandText, ui_colors::theme::BrandDeep, Transparent);
    ui_node::Require<SpriteVisualComponent>(*sample.play).SetCornerRadius(PlaySize / 2);
    static_cast<void>(context_.CreateIcon(*sample.play, Middle((PlaySize - PlayIcon) / 2, PlayIcon, PlayIcon, PlaySize),
                                          "Icons.play", ui_colors::White, "Icon"));
    return sample;
}

SkinMixDialog::CandidateRow SkinMixDialog::MakeCandidateRow(Visual2DNode &box)
{
    const auto &fonts = context_.Fonts();
    constexpr float TextLeft = BoxInset + CandidateBoxWidth + TextGap, TextTop = (CandidateRowHeight - 20) / 2;
    const float right = box.NodeSize().width;
    CandidateRow row{.box = box,
                     .sample = MakeSample(box, {BoxInset, BoxInset, CandidateBoxWidth, CandidateBoxHeight})};
    row.name = CreateCaption(fonts, box, {TextLeft, TextTop, 1, 20}, NameSize, NameWeight, HeadingColor, "Name");
    row.follows = CreateCaption(fonts, box, {TextLeft, TextTop, 1, 20}, NameSize, FollowWeight, FollowColor, "Follows");
    row.check = context_.CreateIcon(box, Middle(right - RowPadding - 2 * CheckSize, CheckSize, CheckSize, CandidateRowHeight),
                                    "Icons.check", ChosenColor, "Check");
    return row;
}

SkinMixDialog::PartRow SkinMixDialog::MakePartRow(Visual2DNode &box)
{
    constexpr float TextLeft = BoxInset + PartBoxWidth + TextGap;
    const float right = box.NodeSize().width - RowPadding;
    PartRow row{.box = box,
                .sample = MakeSample(box, {BoxInset, (PartRowHeight - PartBoxHeight) / 2, PartBoxWidth, PartBoxHeight})};
    SetPanelColor(box, Transparent);
    row.name = CreateCaption(context_.Fonts(), box, {TextLeft, 12, right - ListWidth - TextGap - TextLeft, 20}, NameSize,
                             NameWeight, HeadingColor, "Name");
    row.list = ui_kit::Dropdown(context_.Theme().FormDropdown(), box, Middle(right - ListWidth, ListWidth, ListHeight, PartRowHeight),
                                {}, "List");
    ConfigureCombo(*row.list);
    AddFieldLine(box, *row.list, "ListLine");
    row.rule = CreateSprite(box, {0, 0, right, Line}, {}, "Rule");
    SetPanelColor(*row.rule, ui_colors::theme::Rule);
    return row;
}

const Visual2DNode *SkinMixDialog::Panel() const noexcept
{
    return IsOpen() ? modal_.Body().Parent() : nullptr;
}

void SkinMixDialog::Open()
{
    skins_ = context_.Skin().AvailableNames();
    modal_.SetStatus({});
    ListPlaces();
    RefreshTexts();
    Layout();
    modal_.SetVisible(true);
    ChoosePlace(place_);
}

void SkinMixDialog::Close() noexcept
{
    modal_.SetVisible(false);
    sounds_.Stop();
    parts_.ForEach([](const PartRow &row, std::size_t) { ui_kit::DropdownOf(*row.list).Close(); });
    // The images go with the window; the next Open reads what it shows.
    const auto clear = [](auto &row, std::size_t)
    {
        row.sample.cell.Clear();
        row.sample.found = false;
    };
    candidates_.ForEach(clear);
    parts_.ForEach(clear);
}

void SkinMixDialog::RefreshTexts()
{
    const auto &texts = context_.Texts();
    modal_.SetTexts(texts.Get("Options.skinMix"), texts.Get("Options.skinMixReset"), L"", texts.Get("Options.skinMixDone"));
    if (!IsOpen())
        return;
    ShowTitle();
    tree_.ShowAgain();
    candidates_.ShowAgain();
    parts_.ShowAgain();
}

void SkinMixDialog::Layout()
{
    modal_.Layout(BodyHeight);
    treeFrame_->SetBounds({0, 0, TreeWidth, BodyHeight});
    tree_.SetBounds({Line, Line, TreeWidth - 2 * Line, BodyHeight - 2 * Line});
    LayoutLists();
}

void SkinMixDialog::LayoutLists()
{
    const float width = modal_.BodyWidth() - RightLeft, room = BodyHeight - ListTop;
    const float wanted = CandidateRowHeight * static_cast<float>(choices_.size());
    const std::size_t below = Place(place_).below.size();
    const float partsWanted = PartRowHeight * static_cast<float>(below);
    const float partsLeast = PartRowHeight * static_cast<float>(std::min(below, LeastPartRows));
    const float gap = below > 0 ? ListGap : 0;
    const float listHeight = std::min(wanted, room - gap - partsLeast);
    listFrame_->SetBounds({RightLeft, room - listHeight, width, listHeight});
    candidates_.SetBounds({RightLeft, room - listHeight, width, listHeight});
    const float partsHeight = std::min(partsWanted, room - gap - listHeight);
    parts_.SetBounds({RightLeft, room - listHeight - gap - partsHeight, width, partsHeight});
    parts_.Node().SetVisible(below > 0);
}

void SkinMixDialog::ListPlaces()
{
    listed_.clear();
    AddPlaces(0);
    tree_.SetCount(listed_.size());
}

void SkinMixDialog::AddPlaces(const std::size_t place)
{
    listed_.push_back(place);
    if (open_[place])
        for (const auto below : Place(place).below)
            AddPlaces(below);
}

std::wstring SkinMixDialog::NameOf(const std::size_t place) const
{
    const auto &shown = Place(place);
    if (shown.IsLeaf())
        return WideText(shown.label);
    const std::string key = "SkinPlaces." + shown.name;
    return std::wstring(context_.Texts().Get(key));
}

std::wstring SkinMixDialog::SameAs(const std::size_t place) const
{
    return context_.Texts().Format("Options.skinMixSameAs", NameOf(Place(place).above.value_or(0)));
}

std::optional<std::wstring> SkinMixDialog::ChosenSkin(const std::size_t place) const
{
    const auto &choices = context_.Skin().Choices();
    const auto found = choices.find(Place(place).name);
    return found == choices.end() ? std::nullopt : std::optional{found->second};
}

std::wstring SkinMixDialog::ShownSkin(std::string_view place) const
{
    const auto &choices = context_.Skin().Choices();
    for (; !place.empty(); place = skin_tree::Above(place))
        if (const auto found = choices.find(place); found != choices.end())
            return found->second;
    return context_.Skin().CurrentName();
}

std::vector<std::optional<std::wstring>> SkinMixDialog::CandidatesOf(const std::size_t place) const
{
    std::vector<std::optional<std::wstring>> candidates;
    if (Place(place).above)
        candidates.emplace_back(std::nullopt);
    candidates.insert(candidates.end(), skins_.begin(), skins_.end());
    return candidates;
}

void SkinMixDialog::ShowTitle()
{
    // "Taiko / Circle": the group above in a faint colour, but for the first groups.
    const auto above = Place(place_).above;
    const bool shown = above && Place(*above).above;
    ui_modal::SetText(context_.Fonts(), *titleAbove_, shown ? NameOf(*above) + L" /" : std::wstring{});
    ui_modal::SetText(context_.Fonts(), *title_, NameOf(place_));
    PlaceTitle();
}

void SkinMixDialog::PlaceTitle()
{
    const float width = modal_.BodyWidth() - RightLeft;
    const bool above = !ui_node::TextOf(*titleAbove_).Text().empty();
    const float used = above ? WidthOf(*titleAbove_, TitleSize) + TitleGap : 0;
    ui_modal::Place(*titleAbove_, {RightLeft, 0, width, TitleHeight}, BodyHeight);
    ui_modal::Place(*title_, {RightLeft + used, 0, width - used, TitleHeight}, BodyHeight);
}

void SkinMixDialog::PlaceFollowed(const CandidateRow &row)
{
    const Rect name = row.name->Bounds();
    const float used = WidthOf(*row.name, NameSize) + TextGap;
    row.follows->SetBounds({name.x + used, name.y, std::max(1.0F, name.width - used), name.height});
}

void SkinMixDialog::ShowPlace(PlaceRow &row, const std::size_t place)
{
    const auto &fonts = context_.Fonts();
    const auto &shown = Place(place);
    const bool chosen = place == place_, own = ChosenSkin(place).has_value();
    SetColors(*row.box, chosen ? ui_colors::theme::Brand : Transparent, chosen ? ui_colors::theme::Brand : RowHover,
              chosen ? ui_colors::theme::Brand : RowChosen, Transparent);
    const float left = Indent * static_cast<float>(shown.depth);
    row.fold->SetVisible(!shown.below.empty());
    row.fold->SetPosition({left, (PlaceRowHeight - FoldSize) / 2});
    context_.SetIconKey(*row.foldIcon, open_[place] ? "Icons.chev-down" : "Icons.chev-right");
    TintIcon(*row.foldIcon, chosen ? ui_colors::White : ui_colors::theme::Caption);
    const float nameLeft = left + FoldSize + 2;
    const float room = row.skin->Position().x - nameLeft - 2 * DotGap - DotSize;
    const auto name = ShortenText(NameOf(place), NameSize, room);
    const float nameWidth = std::min(room, EstimateTextWidth(name, NameSize));
    row.name->SetBounds({nameLeft, 4, room, 18});
    SetCaption(fonts, *row.name, name);
    ui_node::TextOf(*row.name).SetTextColor(chosen ? ui_colors::White : HeadingColor);
    // The whole always has a skin of its own, so only the places below it are marked.
    row.dot->SetVisible(own && shown.above.has_value());
    row.dot->SetPosition({nameLeft + nameWidth + DotGap, (PlaceRowHeight - DotSize) / 2});
    ShowCut(fonts, *row.skin, ShownSkin(shown.name), NameSize);
    StyleSkin(*row.skin, own, ChosenColor);
    if (chosen)
        ui_node::TextOf(*row.skin).SetTextColor(ui_colors::White);
}

void SkinMixDialog::ShowSample(Sample &sample, const std::size_t place, std::optional<std::wstring> skin)
{
    const bool same = sample.place == place && sample.skin == skin;
    if (!same)
        sample.cell.Clear();
    sample.place = place;
    sample.skin = std::move(skin);
    sample.found = false;
    const bool pictures = !Place(place).pictures.empty();
    sample.cell.Node().SetVisible(pictures);
    sample.play->SetVisible(!pictures);
}

void SkinMixDialog::ShowCandidate(CandidateRow &row, const std::size_t index)
{
    const auto &fonts = context_.Fonts();
    const auto &skin = choices_[index];
    const bool chosen = skin == ChosenSkin(place_);
    const auto background = chosen ? RowChosen : Transparent;
    SetColors(*row.box, background, chosen ? RowChosen : RowHover, RowChosen, background);
    ShowSample(row.sample, place_, skin);
    const float left = row.name->Position().x;
    const float room = row.check->Position().x - left - TextGap;
    row.name->SetBounds({left, row.name->Position().y, room, row.name->NodeSize().height});
    ShowCut(fonts, *row.name, skin ? *skin : SameAs(place_), NameSize);
    ui_node::TextOf(*row.name).SetTextColor(chosen ? ChosenColor : HeadingColor);
    row.check->SetVisible(chosen);
    row.follows->SetVisible(!skin);
    if (skin)
        return;
    PlaceFollowed(row);
    ShowCut(fonts, *row.follows, ShownSkin(skin_tree::Above(Place(place_).name)), NameSize);
}

void SkinMixDialog::ShowPart(PartRow &row, const std::size_t place)
{
    const auto own = ChosenSkin(place);
    ShowSample(row.sample, place, own);
    ShowCut(context_.Fonts(), *row.name, NameOf(place), NameSize);
    std::vector<std::wstring> items{SameAs(place)};
    items.insert(items.end(), skins_.begin(), skins_.end());
    auto &list = ui_kit::DropdownOf(*row.list);
    list.SetItems(std::move(items));
    const auto skin = own ? std::ranges::find(skins_, *own) : skins_.end();
    static_cast<void>(list.SetSelectedIndex(skin == skins_.end() ? 0 : static_cast<std::size_t>(skin - skins_.begin()) + 1));
    DropdownStyle look = context_.Theme().FormDropdown();
    look.value.weight = own ? ChosenWeight : FollowWeight;
    look.value.color = own ? ChosenColor : FollowColor;
    list.SetStyle(std::move(look));
}

void SkinMixDialog::FollowRows()
{
    const auto clear = [](auto &row)
    {
        row.sample.cell.Clear();
        row.sample.found = true;
    };
    tree_.Follow([this](PlaceRow &row, const std::size_t index) { ShowPlace(row, listed_[index]); }, [](PlaceRow &) {});
    candidates_.Follow([this](CandidateRow &row, const std::size_t index) { ShowCandidate(row, index); }, clear);
    parts_.Follow([this](PartRow &row, const std::size_t index) { ShowPart(row, Place(place_).below[index]); }, clear);
}

void SkinMixDialog::FindFiles()
{
    bool found = false;
    const auto find = [this, &found](auto &row, std::size_t)
    {
        if (found || row.sample.found)
            return;
        found = true;
        FindFiles(row.sample);
    };
    candidates_.ForEach(find);
    parts_.ForEach(find);
}

void SkinMixDialog::FindFiles(Sample &sample)
{
    sample.found = true;
    const auto &place = Place(sample.place);
    std::vector<std::filesystem::path> pictures;
    pictures.reserve(place.pictures.size());
    for (const auto &element : place.pictures)
        pictures.push_back(context_.Skin().CandidateImage(place.name, sample.skin, element));
    sample.cell.Show(std::move(pictures));
}

void SkinMixDialog::PlaySounds(const Sample &sample)
{
    const auto &place = Place(sample.place);
    std::vector<std::filesystem::path> files;
    for (const auto &element : place.sounds)
        files.push_back(context_.Skin().CandidateSound(place.name, sample.skin, element));
    sounds_.Play(files, context_.Settings().Values().volumes.Effects());
}

void SkinMixDialog::Update(const double elapsedSeconds)
{
    if (!IsOpen())
        return;
    FollowRows();
    FindFiles();
    sounds_.Update(elapsedSeconds);
    shownSeconds_ += elapsedSeconds;
    const auto step = static_cast<std::size_t>(shownSeconds_ / StepSeconds);
    const float pixelScale = context_.Canvas().PixelScale() * modal_.Scale();
    const auto update = [&](auto &row, std::size_t) { row.sample.cell.Update(step, elapsedSeconds, pixelScale); };
    candidates_.ForEach(update);
    parts_.ForEach(update);
    PlaceTitle();
    candidates_.ForEach(
        [](const CandidateRow &row, std::size_t)
        {
            if (row.follows->IsVisible())
                PlaceFollowed(row);
        });
}

std::size_t SkinMixDialog::HeldImages()
{
    std::size_t held = 0;
    const auto count = [&held](const auto &row, std::size_t) { held += row.sample.cell.HeldImages(); };
    candidates_.ForEach(count);
    parts_.ForEach(count);
    return held;
}

void SkinMixDialog::ChoosePlace(const std::size_t place)
{
    place_ = place;
    shownSeconds_ = 0;
    sounds_.Stop();
    choices_ = CandidatesOf(place);
    LayoutLists();
    candidates_.SetCount(choices_.size());
    parts_.SetCount(Place(place).below.size());
    parts_.ScrollToStart();
    tree_.ShowAgain();
    const auto chosen = std::ranges::find(choices_, ChosenSkin(place));
    candidates_.ScrollToStart();
    if (chosen != choices_.end())
        candidates_.ScrollToShow(static_cast<std::size_t>(chosen - choices_.begin()));
    ShowTitle();
    FollowRows();
    context_.InvalidateHitTest();
}

void SkinMixDialog::ToggleFold(const std::size_t place)
{
    open_[place] = !open_[place];
    ListPlaces();
    FollowRows();
    context_.InvalidateHitTest();
}

void SkinMixDialog::ChooseSkin(const std::size_t place, std::optional<std::wstring> skin)
{
    if (skin == ChosenSkin(place))
        return;
    Save({SkinChoiceChange{Place(place).name, std::move(skin)}});
}

void SkinMixDialog::Reset()
{
    std::vector<SkinChoiceChange> changes;
    const auto &place = Place(place_).name;
    for (const auto &[chosen, skin] : context_.Skin().Choices())
        if (chosen != skin_tree::Whole && skin_tree::IsWithin(chosen, place))
            changes.push_back({chosen, std::nullopt});
    if (!changes.empty())
        Save(changes);
}

void SkinMixDialog::Save(const std::vector<SkinChoiceChange> &changes)
{
    const auto failed = context_.Skin().Choose(changes);
    modal_.SetStatus(failed ? WideText(*failed) : std::wstring{});
    if (!failed)
        context_.SkinChanged();
    context_.RefreshTexts();
    Layout();
    FollowRows();
    context_.InvalidateHitTest();
}

bool SkinMixDialog::ProcessClick(const NodeId source)
{
    // What was clicked is found first: answering it gives the rows other entries.
    std::optional<std::size_t> fold, place, candidate;
    const Sample *sounds = nullptr;
    tree_.ForEach(
        [&](const PlaceRow &row, const std::size_t index)
        {
            if (row.fold->Id() == source)
                fold = listed_[index];
            else if (row.box->Id() == source)
                place = listed_[index];
        });
    const auto findSounds = [&](const auto &row, std::size_t)
    {
        if (row.sample.play->Id() == source)
            sounds = &row.sample;
    };
    candidates_.ForEach(findSounds);
    parts_.ForEach(findSounds);
    candidates_.ForEach(
        [&](const CandidateRow &row, const std::size_t index)
        {
            if (row.box->Id() == source)
                candidate = index;
        });
    if (fold)
        ToggleFold(*fold);
    else if (place)
        ChoosePlace(*place);
    else if (candidate)
        ChooseSkin(place_, choices_[*candidate]);
    else if (sounds != nullptr)
        PlaySounds(*sounds);
    else
        return false;
    return true;
}

bool SkinMixDialog::ProcessAction(const Action &action)
{
    if (!IsOpen())
        return false;
    if (const auto selected = action.SelectedIndex())
    {
        std::optional<std::size_t> part;
        parts_.ForEach(
            [&](const PartRow &row, const std::size_t index)
            {
                if (row.list->Id() == action.source)
                    part = Place(place_).below[index];
            });
        if (!part)
            return false;
        ChooseSkin(*part, *selected == 0 ? std::nullopt : std::optional{skins_[*selected - 1]});
        return true;
    }
    if (action.Type() != ActionType::Clicked || !modal_.Owns(action.source))
        return false;
    if (modal_.IsPrimary(action.source) || modal_.IsClose(action.source))
        Close();
    else if (modal_.IsReset(action.source))
        Reset();
    else
        return ProcessClick(action.source);
    context_.InvalidateHitTest();
    return true;
}

void SkinMixDialog::ProcessInput(const InputState &input, const KeyboardResult &keys)
{
    if (!IsOpen())
        return;
    if (const auto click = modal_.KeyClick(input, keys))
        static_cast<void>(ProcessAction(*click));
}

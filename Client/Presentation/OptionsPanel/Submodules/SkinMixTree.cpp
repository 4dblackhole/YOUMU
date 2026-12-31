#include "SkinMixTree.h"
#include "SkinMixStyle.h"

#include <algorithm>

using namespace PhantomCore;

using namespace options_ui;
using namespace skin_mix_ui;

namespace
{
    // A line around the list, and rows with a fold arrow, the name, a dot and the skin at the right end.
    constexpr float Line = 1, RowHeight = 26, Indent = 20, FoldSize = 24, FoldIcon = 13;
    constexpr float DotSize = 7, DotGap = 8, SkinWidth = 132, TextTop = 4, TextHeight = 18;
} // namespace

SkinMixTree::SkinMixTree(OptionsContext &context, const SkinMixModel &model, Visual2DNode &body)
    : context_(context), model_(model), frame_(CreateSprite(body, {}, {}, "Options.SkinMix.TreeFrame")),
      rows_(context.Theme(), body, RowHeight, "Options.SkinMix.Places", [this](Visual2DNode &box) { return MakeRow(box); }),
      open_(model.Places().size())
{
    SetPanelColor(*frame_, ListColor);
    AddOutline(*frame_);
    // The groups show; the single elements of the lowest groups stay folded.
    for (std::size_t index = 0; index < open_.size(); ++index)
        open_[index] = std::ranges::any_of(model.Place(index).below,
                                           [&model](const std::size_t below) { return !model.Place(below).IsLeaf(); });
    ListPlaces();
}

SkinMixTree::Row SkinMixTree::MakeRow(Visual2DNode &box)
{
    const auto &fonts = context_->Fonts();
    Row row;
    row.box = box;
    row.fold = ui_kit::Button(context_->Theme().GhostButton(), box, {0, 1, FoldSize, FoldSize}, L"", "Fold");
    row.foldIcon = context_->CreateIcon(*row.fold, Middle((FoldSize - FoldIcon) / 2, FoldIcon, FoldIcon, FoldSize),
                                        "Icons.chev-down", ui_colors::theme::Caption, "Icon");
    row.name = CreateCaption(fonts, box, {0, TextTop, 1, TextHeight}, NameSize, NameWeight, HeadingColor, "Name");
    row.dot = CreateSprite(box, {0, 0, DotSize, DotSize}, {}, "Dot");
    SetPanelColor(*row.dot, ui_colors::theme::Sun);
    ui_node::Require<SpriteVisualComponent>(*row.dot).SetCornerRadius(DotSize / 2);
    row.skin = CreateCaption(fonts, box, {box.NodeSize().width - SkinWidth - RowPadding, TextTop, SkinWidth, TextHeight},
                             NameSize, FollowWeight, FollowColor, "Skin");
    ui_node::TextOf(*row.skin).SetHorizontalAlignment(TextAlignment::Trailing);
    return row;
}

void SkinMixTree::SetBounds(const Rect bounds)
{
    frame_->SetBounds(bounds);
    rows_.SetBounds({bounds.x + Line, bounds.y + Line, bounds.width - 2 * Line, bounds.height - 2 * Line});
}

void SkinMixTree::ListPlaces()
{
    listed_.clear();
    AddPlaces(0);
    rows_.SetCount(listed_.size());
}

void SkinMixTree::AddPlaces(const std::size_t place)
{
    listed_.push_back(place);
    if (open_[place])
        for (const auto below : model_->Place(place).below)
            AddPlaces(below);
}

void SkinMixTree::Follow()
{
    rows_.Follow([this](const Row &row, const std::size_t index) { Show(row, listed_[index]); }, [](const Row &) {});
}

void SkinMixTree::Show(const Row &row, const std::size_t place)
{
    const auto &fonts = context_->Fonts();
    const auto &shown = model_->Place(place);
    const bool chosen = place == model_->ChosenPlace(), own = model_->ChosenSkin(place).has_value();
    SetColors(*row.box, chosen ? ui_colors::theme::Brand : Transparent, chosen ? ui_colors::theme::Brand : RowHover,
              chosen ? ui_colors::theme::Brand : RowChosen, Transparent);
    const float left = Indent * static_cast<float>(shown.depth);
    row.fold->SetVisible(!shown.IsLeaf());
    row.fold->SetPosition({left, (RowHeight - FoldSize) / 2});
    context_->SetIconKey(*row.foldIcon, open_[place] ? "Icons.chev-down" : "Icons.chev-right");
    TintIcon(*row.foldIcon, chosen ? ui_colors::White : ui_colors::theme::Caption);
    const float nameLeft = left + FoldSize + 2;
    const float room = row.skin->Position().x - nameLeft - 2 * DotGap - DotSize;
    const auto name = ShortenText(model_->NameOf(place), NameSize, room);
    const float nameWidth = std::min(room, EstimateTextWidth(name, NameSize));
    row.name->SetBounds({nameLeft, TextTop, room, TextHeight});
    SetCaption(fonts, *row.name, name);
    ui_node::TextOf(*row.name).SetTextColor(chosen ? ui_colors::White : HeadingColor);
    // The whole always has a skin of its own, so only the places below it are marked.
    row.dot->SetVisible(own && shown.above.has_value());
    row.dot->SetPosition({nameLeft + nameWidth + DotGap, (RowHeight - DotSize) / 2});
    ShowCut(fonts, *row.skin, model_->SkinInUse(place));
    auto &skin = ui_node::TextOf(*row.skin);
    skin.SetFontWeight(own ? ChosenWeight : FollowWeight);
    const auto skinColor = own ? ChosenColor : FollowColor;
    skin.SetTextColor(chosen ? ui_colors::White : skinColor);
}

std::optional<std::size_t> SkinMixTree::PlaceAt(const NodeId node)
{
    std::optional<std::size_t> place;
    rows_.ForEach(
        [&](const Row &row, const std::size_t index)
        {
            if (row.box->Id() == node)
                place = listed_[index];
        });
    return place;
}

bool SkinMixTree::ToggleFold(const NodeId node)
{
    std::optional<std::size_t> place;
    rows_.ForEach(
        [&](const Row &row, const std::size_t index)
        {
            if (row.fold->Id() == node)
                place = listed_[index];
        });
    if (!place)
        return false;
    open_[*place] = !open_[*place];
    ListPlaces();
    return true;
}

#include "SkinMixModel.h"
#include "App/SkinTree.h"

#include <utility>

void SkinMixModel::ChoosePlace(const std::size_t place)
{
    place_ = place;
    candidates_.clear();
    if (Place(place).above)
        candidates_.emplace_back(std::nullopt);
    candidates_.insert(candidates_.end(), skins_.begin(), skins_.end());
}

std::wstring SkinMixModel::NameOf(const std::size_t place) const
{
    const std::string key = "SkinPlaces." + Place(place).name;
    return std::wstring(context_->Texts().Get(key));
}

std::wstring SkinMixModel::SameAs(const std::size_t place) const
{
    return context_->Texts().Format("Options.skinMixSameAs", NameOf(Place(place).above.value_or(0)));
}

std::optional<std::wstring> SkinMixModel::ChosenSkin(const std::size_t place) const
{
    return context_->Skin().ChosenFor(Place(place).name);
}

std::wstring SkinMixModel::SkinInUse(const std::size_t place) const
{
    return context_->Skin().InUseFor(Place(place).name);
}

std::wstring SkinMixModel::FollowedSkin(const std::size_t place) const
{
    return context_->Skin().InUseFor(skin_tree::Above(Place(place).name));
}

SkinChoiceChange SkinMixModel::Choice(const std::size_t place, std::optional<std::wstring> skin) const
{
    return {Place(place).name, std::move(skin)};
}

std::vector<SkinChoiceChange> SkinMixModel::ResetChoices() const
{
    std::vector<SkinChoiceChange> changes;
    const auto &place = Place(place_).name;
    for (const auto &[chosen, skin] : context_->Skin().Choices())
        if (chosen != skin_tree::Whole && skin_tree::IsWithin(chosen, place))
            changes.push_back({chosen, std::nullopt});
    return changes;
}

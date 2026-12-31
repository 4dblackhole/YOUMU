#include "SkinMixSample.h"
#include "SkinMixStyle.h"

#include <utility>

using namespace PhantomCore;

using namespace options_ui;
using namespace skin_mix_ui;

namespace
{
    constexpr float PlaySize = 28, PlayIcon = 12;
} // namespace

SkinMixSample::SkinMixSample(OptionsContext &context, const SkinMixModel &model, Visual2DNode &box, const Rect bounds)
    : context_(context), model_(model), cell_(context.Visuals(), context.Skin(), box, bounds, "Pictures"),
      play_(ui_kit::Button(context.Theme().GhostButton(), box,
                           {bounds.x + (bounds.width - PlaySize) / 2, bounds.y + (bounds.height - PlaySize) / 2, PlaySize,
                            PlaySize},
                           L"", "Play"))
{
    SetColors(*play_, ui_colors::theme::Brand, ui_colors::theme::BrandText, ui_colors::theme::BrandDeep, Transparent);
    ui_node::Require<SpriteVisualComponent>(*play_).SetCornerRadius(PlaySize / 2);
    static_cast<void>(context.CreateIcon(*play_, Middle((PlaySize - PlayIcon) / 2, PlayIcon, PlayIcon, PlaySize),
                                         "Icons.play", ui_colors::White, "Icon"));
}

void SkinMixSample::Show(const std::size_t place, std::optional<std::wstring> skin)
{
    const bool same = place_ == place && skin_ == skin;
    if (!same)
        cell_.Clear();
    place_ = place;
    skin_ = std::move(skin);
    found_ = false;
    const bool pictures = !model_->Place(place).pictures.empty();
    cell_.Node().SetVisible(pictures);
    play_->SetVisible(!pictures);
}

void SkinMixSample::Clear() noexcept
{
    cell_.Clear();
    found_ = true;
}

bool SkinMixSample::FindFiles()
{
    if (found_)
        return false;
    found_ = true;
    const auto &place = model_->Place(place_);
    std::vector<std::filesystem::path> pictures;
    pictures.reserve(place.pictures.size());
    for (const auto &element : place.pictures)
        pictures.push_back(context_->Skin().CandidateImage(place.name, skin_, element));
    cell_.Show(std::move(pictures));
    return true;
}

void SkinMixSample::Update(const std::size_t step, const double elapsedSeconds, const float pixelScale)
{
    cell_.Update(step, elapsedSeconds, pixelScale);
}

std::vector<std::filesystem::path> SkinMixSample::Sounds() const
{
    const auto &place = model_->Place(place_);
    std::vector<std::filesystem::path> files;
    files.reserve(place.sounds.size());
    for (const auto &element : place.sounds)
        files.push_back(context_->Skin().CandidateSound(place.name, skin_, element));
    return files;
}

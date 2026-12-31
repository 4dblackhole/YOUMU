#include "SkinPreviewCell.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/NodeParts.h"
#include "Presentation/UiColors.h"

#include <algorithm>
#include <utility>

using namespace PhantomCore;

namespace
{
    // Dark, because most of the pictures are light and made for a dark lane or a coloured panel.
    constexpr auto BoxColor = ui_colors::Rgb(0x1B2436);

    // A picture's side of the box, given its length at the picture's ratio. A file read smaller has whole pixels, so
    // its ratio is off by up to one of them: a side that close to the box's is the box's, or a line of it would show.
    [[nodiscard]] float SideInBox(const float length, const float pixels, const float room)
    {
        return room - length < room / pixels ? room : length;
    }

    void SetOpacity(Visual2DNode &sprite, const float opacity)
    {
        ui_node::PaintSprite(sprite, ui_colors::Faded(ui_colors::White, opacity));
    }
} // namespace

SkinPreviewCell::SkinPreviewCell(ScreenVisual2DManager *visuals, const SkinSetSelection &skin, Visual2DNode &parent,
                                 const Rect bounds, std::string name)
    : visuals_(visuals), skin_(skin), box_(CreateSprite(parent, bounds, {}, std::move(name)))
{
    ui_node::PaintSprite(*box_, BoxColor);
    for (auto *const picture : {&former_, &shown_})
    {
        picture->sprite = CreateSprite(*box_, {}, {}, "Picture");
        picture->sprite->SetVisible(false);
    }
    if (visuals_)
        read_.emplace(*visuals_);
}

void SkinPreviewCell::Show(std::vector<std::filesystem::path> pictures)
{
    if (pictures == pictures_)
        return;
    // The picture that shows stays until the first of the new ones is there.
    pictures_ = std::move(pictures);
    if (pictures_.empty())
        Clear();
}

void SkinPreviewCell::Clear() noexcept
{
    pictures_.clear();
    Drop(former_);
    Drop(shown_);
    shownPath_.reset();
    readPath_.reset();
    next_.Reset();
    if (read_)
        read_->Clear();
    fade_ = FadeSeconds;
}

void SkinPreviewCell::Drop(Picture &picture) noexcept
{
    picture.sprite->SetVisible(false);
    ui_node::Require<SpriteVisualComponent>(*picture.sprite).SetImage({});
    picture.image.Reset();
}

std::size_t SkinPreviewCell::HeldImages() const noexcept
{
    const bool reading = readPath_.has_value() && !unreadable_;
    return static_cast<std::size_t>(static_cast<bool>(shown_.image)) +
           static_cast<std::size_t>(static_cast<bool>(former_.image)) + static_cast<std::size_t>(reading);
}

void SkinPreviewCell::Update(const std::size_t step, const double elapsedSeconds, const float pixelScale)
{
    if (!read_ || pictures_.empty())
        return;
    if (fade_ < FadeSeconds)
    {
        Fade(elapsedSeconds);
        return; // The next picture is read once the former one is let go.
    }
    const auto &due = pictures_[step % pictures_.size()];
    const bool showsDue = shownPath_ == due;
    const auto &wanted = showsDue ? pictures_[(step + 1) % pictures_.size()] : due;
    if (shownPath_ == wanted)
        return;
    Read(wanted, pixelScale);
    const bool there = next_ || unreadable_;
    if (!showsDue && there)
        Change(due);
}

void SkinPreviewCell::Read(const std::filesystem::path &path, const float pixelScale)
{
    if (readPath_ != path)
    {
        readPath_ = path;
        next_.Reset();
        triedDefault_ = unreadable_ = false;
        read_->SetScreen(ImageFitFor(box_->NodeSize(), pixelScale));
        read_->Start(path);
    }
    if (next_ || unreadable_)
        return;
    auto outcome = read_->Update();
    if (outcome.image)
        next_ = std::move(outcome.image);
    if (!outcome.failure)
        return;
    // As in the game: a picture that does not read gives way to the Default Skin's.
    const auto fallback = triedDefault_ ? std::filesystem::path{} : skin_->DefaultImageFor(path);
    triedDefault_ = true;
    if (fallback.empty())
        unreadable_ = true;
    else
        read_->Start(fallback);
}

void SkinPreviewCell::Change(const std::filesystem::path &path)
{
    std::swap(shown_, former_);
    Drop(shown_);
    shown_.image = std::move(next_);
    shownPath_ = path;
    readPath_.reset();
    read_->Clear();
    fade_ = 0;
    // The one that comes lies over the one that goes.
    shown_.sprite->SetZIndex(1);
    former_.sprite->SetZIndex(0);
    Fit(shown_);
    Fade(0);
}

void SkinPreviewCell::Fit(Picture &picture)
{
    const auto size = picture.image ? DrawableImageSize(*visuals_, picture.image.Get()) : std::nullopt;
    if (!size)
        return;
    const auto room = box_->NodeSize();
    const float scale = std::min(room.width / size->width, room.height / size->height);
    const float width = SideInBox(size->width * scale, size->width, room.width);
    const float height = SideInBox(size->height * scale, size->height, room.height);
    picture.sprite->SetBounds({(room.width - width) / 2, (room.height - height) / 2, width, height});
    ui_node::Require<SpriteVisualComponent>(*picture.sprite).SetImage(picture.image.Get());
    picture.sprite->SetVisible(true);
}

void SkinPreviewCell::Fade(const double elapsedSeconds)
{
    fade_ += elapsedSeconds;
    const auto share = static_cast<float>(std::clamp(fade_ / FadeSeconds, 0.0, 1.0));
    SetOpacity(*shown_.sprite, share);
    SetOpacity(*former_.sprite, 1 - share);
    if (fade_ >= FadeSeconds)
        Drop(former_);
}

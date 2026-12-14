#include "GameplayProgressView.h"
#include "Presentation/SkinVisualComponent.h"
#include "App/AssetPaths.h"
#include "Presentation/DisplayText.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiFonts.h"
#include "Mode/Submodules/PlaySession.h"

#include <algorithm>
#include <stdexcept>

using namespace PhantomCore;

namespace
{

    constexpr float AssetScale = 2.0F / 3.0F;
    constexpr float TextInset = 32.0F;

    template <typename Component> Component &RequireComponent(Visual2DNode &node)
    {
        auto *component = node.GetComponent<Component>();
        if (!component)
            throw std::logic_error("A progress node is missing its presentation component.");
        return *component;
    }
} // namespace

void GameplayProgressView::CacheLastNoteTime(const PlaySession &session)
{
    endTime_.reset();
    // Use surviving playable notes, not authored measure count, expiry windows
    // or processing state. A long note may end after the latest normal head.
    for (const auto &lane : session.Gear().Lanes())
        for (const auto &note : lane.Notes())
        {
            endTime_ = endTime_ ? std::max(*endTime_, note.Timing()) : note.Timing();
            const auto *presentation = session.FindNotePresentation(note.Id());
            if (presentation && presentation->endTime)
                endTime_ = std::max(*endTime_, *presentation->endTime);
        }
}

void GameplayProgressView::Initialize(ScreenVisual2DManager &visuals,
                                      const SkinSetSelection &skin,
                                      const UiFonts &fonts,
                                      Visual2DNode &parent,
                                      const PlaySession &session)
{
    CacheLastNoteTime(session);
    displayedSeconds_.reset();
    fraction_ = 0;
    const auto image = [&visuals, &skin](const wchar_t *name)
    { return LeaseSkinImage(visuals, skin, InGame(skin, std::wstring{L"Progress."} + name)); };
    images_ = {image(L"Background"), image(L"Track"), image(L"Fill"), image(L"Marker")};
    const auto background = images_.background.Get();
    const auto track = images_.track.Get();
    const auto fill = images_.fill.Get();
    const auto marker = images_.marker.Get();
    const auto native = [&visuals](const ImageHandle handle) { return visuals.GetImageSize(handle).value_or(Size{}); };
    height_ = native(background).height * AssetScale;
    trackHeight_ = native(track).height * AssetScale;
    const auto markerNative = native(marker);
    markerSize_ = {markerNative.width * AssetScale, markerNative.height * AssetScale};
    const bool emptyMarker = markerSize_.width <= 0 || markerSize_.height <= 0;
    if (height_ <= 0 || trackHeight_ <= 0 || emptyMarker)
        throw std::logic_error("Progress skin images must have a non-zero size.");

    root_ = CreateSprite(parent, {}, background, "Hud.GameProgress");
    root_->SetZIndex(5);
    track_ = CreateSprite(*root_, {}, track, "Progress.Track");
    fill_ = CreateSprite(*root_, {}, fill, "Progress.Fill");
    fill_->SetZIndex(1);
    marker_ = CreateSprite(*root_, {}, marker, "Progress.Marker");
    marker_->SetZIndex(2);
    CreateTimeLabels(fonts);
    Update(RhythmTime::min());
}

void GameplayProgressView::CreateTimeLabels(const UiFonts &fonts)
{
    const auto total = display_text::MinutesSeconds(std::max(endTime_.value_or(RhythmTime{}).count(), std::int64_t{}) / 1'000'000);
    labelWidth_ = std::max(40.0F, static_cast<float>(total.size()) * 7.0F);
    currentLabel_ = CreateLabel(*root_, {}, L"", "Progress.CurrentTime");
    totalLabel_ = CreateLabel(*root_, {}, total, "Progress.TotalTime");
    for (auto *label : {currentLabel_.Get(), totalLabel_.Get()})
    {
        label->SetZIndex(3);
        auto &text = RequireComponent<TextVisualComponent>(*label);
        auto face = fonts.Number(800, false);
        text.SetFont(std::move(face.font));
        text.SetFontWeight(face.weight);
        text.SetFontSize(12.0F);
        text.SetTextColor(ui_colors::theme::InkSoft);
    }
    RequireComponent<TextVisualComponent>(*totalLabel_)
        .SetHorizontalAlignment(TextAlignment::Trailing);
}

void GameplayProgressView::SetLayout(const Rect bounds)
{
    if (!root_)
        return;
    root_->SetBounds(bounds);
    root_->SetClipRect({0, 0, bounds.width, bounds.height});
    const float inset = std::min(TextInset, bounds.width * 0.05F);
    const float labelWidth = std::min(labelWidth_, bounds.width * 0.25F);
    currentLabel_->SetBounds({inset, 0, labelWidth, bounds.height});
    totalLabel_->SetBounds({bounds.width - inset - labelWidth, 0, labelWidth, bounds.height});
    // Reserve room for the marker at both ends of the track so it cannot
    // overlap the time labels when the viewport becomes narrow.
    const float markerWidth = std::min(markerSize_.width, bounds.width * 0.1F);
    const float trackLeft = inset + labelWidth + markerWidth * 0.5F;
    const float trackWidth = std::max(bounds.width - 2.0F * trackLeft, 0.0F);
    const float trackHeight = std::min(trackHeight_, bounds.height);
    track_->SetBounds({trackLeft, (bounds.height - trackHeight) * 0.5F, trackWidth, trackHeight});
    UpdateFillLayout();
}

void GameplayProgressView::UpdateFillLayout()
{
    const auto track = track_->Bounds();
    fill_->SetVisible(fraction_ > 0 && track.width > 0);
    fill_->SetBounds({track.x, track.y, track.width * fraction_, track.height});
    // Crop instead of compressing the texture as progress changes.
    RequireComponent<SpriteVisualComponent>(*fill_).SetUvTransform({fraction_, 1.0F}, {});
    const auto size = root_->NodeSize();
    const float markerWidth = std::min(markerSize_.width, size.width * 0.1F);
    const float markerHeight = markerSize_.height * markerWidth / markerSize_.width;
    marker_->SetBounds({track.x + track.width * fraction_ - markerWidth * 0.5F, (size.height - markerHeight) * 0.5F,
                        markerWidth, markerHeight});
}

void GameplayProgressView::Update(const RhythmTime time)
{
    if (!root_)
        return;
    const auto end = endTime_.value_or(RhythmTime{});
    const auto elapsed = std::clamp(time, RhythmTime{}, std::max(end, RhythmTime{}));
    if (end.count() > 0)
        fraction_ = static_cast<float>(static_cast<double>(elapsed.count()) / static_cast<double>(end.count()));
    else
        fraction_ = endTime_ && time >= end ? 1.0F : 0.0F;
    UpdateFillLayout();
    const auto seconds = elapsed.count() / 1'000'000;
    if (seconds != displayedSeconds_)
    {
        RequireComponent<TextVisualComponent>(*currentLabel_).SetText(display_text::MinutesSeconds(seconds));
        displayedSeconds_ = seconds;
    }
}

void GameplayProgressView::SetVisible(const bool visible)
{
    if (root_)
        root_->SetVisible(visible);
}

void GameplayProgressView::Shutdown() noexcept
{
    root_.Reset();
    track_.Reset();
    fill_.Reset();
    marker_.Reset();
    currentLabel_.Reset();
    totalLabel_.Reset();
    endTime_.reset();
    displayedSeconds_.reset();
    height_ = trackHeight_ = labelWidth_ = fraction_ = 0;
    markerSize_ = {};
}

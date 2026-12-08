#pragma once

#include "App/AudioVolumes.h"
#include "App/OptionSettings.h"
#include "Presentation/UiFonts.h"
#include "Texts/TextCatalog.h"
#include "PhantomCore.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

// Which volume an Alt+wheel turn changes.
enum class VolumeTarget : std::size_t
{
    Master,
    Music,
    Effects
};

// The volume a target changes.
[[nodiscard]] constexpr AudioVolumes::Channel ChannelOf(const VolumeTarget target) noexcept
{
    if (target == VolumeTarget::Music)
        return &AudioVolumes::music;
    return target == VolumeTarget::Effects ? &AudioVolumes::effects : &AudioVolumes::master;
}

// How much of a meter's track the target's volume fills: its percentage over the top of its range.
[[nodiscard]] constexpr float VolumeFillRatio(const AudioVolumes &volumes, const VolumeTarget target) noexcept
{
    const auto channel = ChannelOf(target);
    return static_cast<float>(volumes.*channel) / static_cast<float>(AudioVolumes::MaximumOf(channel));
}

// Alt+wheel volume step: 5% per wheel notch, kept within the volume's range. Fractional (touchpad) turns round to
// notches.
[[nodiscard]] inline AudioVolumes StepVolume(AudioVolumes volumes, const VolumeTarget target, const float notches)
{
    constexpr int StepPercent = 5;
    const auto channel = ChannelOf(target);
    const auto change = static_cast<int>(std::lround(notches)) * StepPercent;
    volumes.*channel = std::clamp(volumes.*channel + change, 0, AudioVolumes::MaximumOf(channel));
    return volumes;
}

// The osu!-style volume control: Alt+wheel on any screen (gameplay included) changes a volume and shows three
// meters (Master, Music, Effects) at the bottom-right corner. With the pointer on a meter that volume changes,
// otherwise the master. Each change is saved through OptionSettings at once; the title player and song preview
// follow its revision, and gameplay and the editor re-apply the saved volumes while they run.
// It sits on its own Canvas above every screen. Screens ignore the wheel while Alt is held (SceneWheel.h).
class VolumeOverlay final
{
  public:
    static constexpr double ShowSeconds = 1.2;
    // The bottom-right corner it shares with the corner toasts (ToastStack), in 1280x720 canvas units: the right
    // margin, the bottom edge (above the F7 band) and the top of the shown meters.
    static constexpr float CornerMargin = 16, CornerBottom = 40, CornerTop = CornerBottom + 150;

    // fonts, options: the game client's, members declared before this overlay, so they outlive it. Each change is
    // saved through options.
    VolumeOverlay(const UiFonts &fonts, const TextCatalog &texts, OptionSettings &options) noexcept
        : fonts_(fonts), texts_(texts), options_(options)
    {
    }
    VolumeOverlay(const VolumeOverlay &) = delete;
    VolumeOverlay &operator=(const VolumeOverlay &) = delete;

    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, PhantomCore::IWindowControl *window);
    void Shutdown() noexcept;
    // Runs after the screens each frame.
    void Update(const PhantomCore::InputState &input, double deltaSeconds);
    [[nodiscard]] bool IsVisible() const noexcept { return visibleSeconds_ > 0; }

  private:
    struct Meter
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> column, label, track, fill, value;
    };
    [[nodiscard]] std::optional<PhantomCore::Point> CanvasPointer(const PhantomCore::InputState &input) const;
    [[nodiscard]] VolumeTarget TargetAt(std::optional<PhantomCore::Point> pointer) const;
    void Refresh(VolumeTarget target);

    PhantomCore::Borrowed<const UiFonts> fonts_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    PhantomCore::Borrowed<OptionSettings> options_;
    PhantomCore::ScreenCanvasHandle canvas_;
    PhantomCore::Borrowed<PhantomCore::IWindowControl> window_;
    // This and meters_ hold nodes of canvas_, which owns them; Shutdown forgets them as it releases canvas_.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> panel_;
    std::array<Meter, 3> meters_{};
    double visibleSeconds_{};
};

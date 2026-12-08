#pragma once

#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include "Texts/TextCatalog.h"

#include <cstdint>
#include <optional>

// The play settings plate at the right of the loading screen (osu!lazer's player loader):
// background brightness and the pattern's local offset. While the pointer rests on the plate
// (or drags its slider) the attempt waits to start. It owns a Canvas under the pause menu,
// created on first use. Display and pointer handling only; the scene applies the values.
class GameplayLoadingSettings final
{
  public:
    static constexpr std::uint32_t CanvasOrder = 9; // Below the pause menu (10).

    struct Interaction
    {
        bool holdStart{};                      // Pointer over the plate or dragging the slider.
        std::optional<int> brightness;         // Changed while dragging (percent).
        bool brightnessCommitted{};            // The drag ended: save the shown brightness.
        std::int32_t offsetDirection{};        // A -/+ button press: -1 or 1; the scene applies the step.
    };

    // fonts: the game client's, which outlives every Scene and the settings they own.
    GameplayLoadingSettings(PhantomCore::ScreenVisual2DManager &visuals, const TextCatalog &texts,
                            const UiFonts &fonts)
        : visuals_(visuals), texts_(texts), fonts_(fonts)
    {
    }
    ~GameplayLoadingSettings()
    {
        Shutdown();
    }
    GameplayLoadingSettings(const GameplayLoadingSettings &) = delete;
    GameplayLoadingSettings &operator=(const GameplayLoadingSettings &) = delete;

    void Show(std::uint32_t width, std::uint32_t height);
    void Hide() noexcept;
    [[nodiscard]] bool Visible() const noexcept { return visible_; }
    // Values to display; text changes only when a value changes.
    void SetValues(int brightnessPercent, std::int32_t offsetMs);
    [[nodiscard]] Interaction Update(const PhantomCore::InputState &input);
    void OnResize(std::uint32_t width, std::uint32_t height);
    void Shutdown() noexcept;

  private:
    void Create(std::uint32_t width, std::uint32_t height);
    void ShowBrightness(int percent);
    [[nodiscard]] std::optional<PhantomCore::Point> Pointer(const PhantomCore::InputState &input) const;
    // The brightness under pointer on the slider; none while the track has no width.
    [[nodiscard]] std::optional<int> BrightnessAt(PhantomCore::Point pointer) const;

    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    PhantomCore::Borrowed<const UiFonts> fonts_;
    PhantomCore::ScreenCanvasHandle handle_;
    // handle_'s Canvas owns these; Shutdown forgets them before releasing it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> plate_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> track_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> fill_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> knob_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> brightnessValue_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> minus_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> plus_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> offsetValue_;
    std::uint32_t width_{}, height_{};
    std::optional<int> shownBrightness_; // None until the slider first shows a value.
    std::optional<std::int32_t> shownOffset_;
    bool visible_{};
    bool dragging_{};
};

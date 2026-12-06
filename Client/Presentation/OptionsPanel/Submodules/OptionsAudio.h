#pragma once
#include "OptionsCategory.h"
#include "OptionsPercentSlider.h"

#include <array>
#include <optional>

// Audio: the master, music and effects volumes, the middleware, output, driver and mixer buffer, how music is
// loaded, and the global offset (typed or dragged). Output and driver changes are applied to the audio system first and put
// back when the save fails; the buffer is read by the engine at the next start.
class OptionsAudio final : public OptionsCategory
{
  public:
    using OptionsCategory::OptionsCategory;

    [[nodiscard]] std::vector<float> FieldHeights() const override;
    void Create() override;
    void Refresh() override;
    void Shutdown() noexcept override;
    void OnClosed() override;
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action) override;
    [[nodiscard]] OptionsPointer ProcessPointer(const PhantomCore::InputState &input,
                                                std::optional<PhantomCore::Point> canvasPointer,
                                                PhantomCore::NodeId hoveredNode) override;
    // While the offset field has the keyboard the drawer leaves the keys to it.
    [[nodiscard]] bool OwnsKeyboard() const noexcept override;
    void HandleKey(std::uint16_t virtualKey) override;
    void CancelKeyboardEdit() override;
    void AppendCombos(std::vector<PhantomCore::Visual2DNode *> &combos) const override;
    [[nodiscard]] std::wstring Notice() const override;

  private:
    static constexpr std::size_t VolumeSliderCount = 3;

    void CreateVolumeControls();
    void CreateDeviceControls();
    void CreateOffsetControls();
    void RefreshDeviceControls();
    void RefreshOffsetControls();
    bool SelectDevice(const PhantomCore::Action &action);
    void SelectOutput(PhantomCore::AudioOutputBackend output);
    void SelectDriver(int index);
    // Saves the mixer buffer length; the engine reads it at the next start.
    void SelectBuffer(std::size_t index);
    // Saves how music is loaded; the next music loaded uses it.
    void SelectMusicLoading(std::size_t index);
    // The saved buffer differs from the running mixer's, so a restart is still needed.
    [[nodiscard]] bool BufferAwaitsRestart() const noexcept;
    // An empty driver keeps the output's default device.
    void RestoreAudio(PhantomCore::AudioOutputBackend output, std::optional<int> driver, std::string &error);
    [[nodiscard]] std::string DriverName(std::optional<int> index) const;
    [[nodiscard]] bool SavedDriverActive(const SavedAudioDriver &saved) const;
    // The offset box's actions (the engine NumberBox: typing, a drag of 1 ms per Canvas unit, the wheel and Up/Down
    // while it has the keyboard): its ValueCommitted saves the offset. A step made while the box keeps the keyboard
    // (the wheel, Up/Down, held for repeats) waits in pendingOffset_ and is saved once the box gives the keyboard up,
    // so a held key does not write the options file every repeat. False for another control's action.
    bool ProcessOffsetAction(const PhantomCore::Action &action);
    // Saves the offset when it differs from the saved one.
    void SaveOffset(std::int32_t offset);
    // Saves a waiting step (pendingOffset_); true when there was one.
    bool SavePendingOffset();
    // Saves a waiting step and shows the footer's result at once (a failed save too).
    void ShowSavedPendingOffset();
    [[nodiscard]] PhantomCore::NumberBoxComponent &OffsetBox() const;

    std::array<OptionsPercentSlider, VolumeSliderCount> volumes_{};
    // Nodes of the options panel's Canvas, which owns them; Shutdown forgets them before the Canvas goes.
    PhantomCore::Visual2DNode *middlewareLabel_{}, *outputLabel_{}, *driverLabel_{}, *bufferLabel_{},
        *musicLabel_{};
    PhantomCore::Visual2DNode *middlewareCombo_{}, *outputCombo_{}, *driverCombo_{}, *bufferCombo_{},
        *musicCombo_{};
    std::vector<int> driverIndices_;
    // offsetBox_ is the engine number box with its "ms" unit.
    PhantomCore::Visual2DNode *offsetLabel_{}, *offsetBox_{};
    std::optional<std::int32_t> pendingOffset_;
};

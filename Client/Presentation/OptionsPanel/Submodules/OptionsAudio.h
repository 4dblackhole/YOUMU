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
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action) override;
    [[nodiscard]] OptionsPointer ProcessPointer(const PhantomCore::InputState &input,
                                                std::optional<PhantomCore::Point> canvasPointer,
                                                PhantomCore::NodeId hoveredNode) override;
    // While the offset field has the keyboard the drawer leaves the keys to it.
    [[nodiscard]] bool OwnsKeyboard() const noexcept override;
    void HandleKey(std::uint16_t virtualKey) override;
    void CancelKeyboardEdit() override;
    void AppendCombos(std::vector<PhantomCore::Visual2DNode *> &combos) const override;
    void OnToggle() override;
    void OnClosed() override;
    [[nodiscard]] std::wstring Notice() const override;

  private:
    static constexpr std::size_t VolumeSliderCount = 3;

    void CreateVolumeControls();
    void CreateDeviceControls();
    void CreateOffsetControls();
    void RefreshDeviceControls();
    void RefreshOffsetControls();
    void StopDrags() noexcept;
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
    // The offset field's actions: Enter or leaving the field saves the typed offset (an integer within int32, else
    // an error and the saved value back), Escape puts the saved value back, a drag (1 ms per Canvas unit, the
    // engine's NumberScrub) saves at its release. False for another control's action.
    bool ProcessOffsetAction(const PhantomCore::Action &action);
    void ApplyOffset();
    [[nodiscard]] PhantomCore::TextFieldComponent &OffsetInput() const;

    std::array<OptionsPercentSlider, VolumeSliderCount> volumes_{};
    // Nodes of the options panel's Canvas, which owns them; Shutdown forgets them before the Canvas goes.
    PhantomCore::Visual2DNode *middlewareLabel_{}, *outputLabel_{}, *driverLabel_{}, *bufferLabel_{},
        *musicLabel_{};
    PhantomCore::Visual2DNode *middlewareCombo_{}, *outputCombo_{}, *driverCombo_{}, *bufferCombo_{},
        *musicCombo_{};
    std::vector<int> driverIndices_;
    // offsetField_ is the box, offsetInput_ the engine number field filling it.
    PhantomCore::Visual2DNode *offsetLabel_{}, *offsetField_{}, *offsetInput_{}, *offsetUnit_{};
};

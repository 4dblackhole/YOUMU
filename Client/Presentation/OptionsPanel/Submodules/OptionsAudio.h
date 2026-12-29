#pragma once
#include "OptionsCategory.h"
#include "OptionsNumberBox.h"
#include "OptionsPercentSlider.h"

#include <array>
#include <optional>

// Audio: the master, music and effects volumes, the middleware, output, driver and mixer buffer, Strict clock sync
// (a switch, dimmed on an audio system that cannot correct its clock), how music is
// loaded, the global offset (typed or dragged) and, beside it, the output's latency as a number to read. The
// middleware is the one of the next start; output, driver and buffer are those of the middleware that runs
// (AudioMiddlewareChoice). Output and driver changes are applied to the audio system first and put back when the save
// fails. A buffer plays at once on a middleware that opens the device's buffers, and waits for the next start on one
// that does not. Where it plays at once the list is the device's and shows the length that plays: a saved length the
// device does not open stays saved, and plays again on a device that opens it. The output, driver and buffer rows are
// those of the device that plays: when the audio system goes to another by itself (a device is plugged in or taken
// away, Windows has another default one), the rows follow at the drawer's next frame.
class OptionsAudio final : public OptionsCategory
{
  public:
    using OptionsCategory::OptionsCategory;

    [[nodiscard]] OptionsCategoryTitle Title() const override
    {
        return {"Audio", "Icons.volume", "Options.sections.Audio"};
    }

    [[nodiscard]] std::vector<float> FieldHeights() const override;
    void Create() override;
    void Refresh() override;
    void Update() override;
    void OnVolumesChanged() override;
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
    [[nodiscard]] std::wstring Notice() const override;

  private:
    static constexpr std::size_t VolumeSliderCount = 3;

    void CreateVolumeControls();
    void CreateDeviceControls();
    void CreateOffsetControls();
    void RefreshDeviceControls();
    void CreateClockSyncControls();
    void RefreshClockSync();
    // Applies it to the audio system, then saves it; a refusal shows its reason and saves nothing.
    void SelectClockSync(bool on);
    void RefreshOffsetControls();
    bool SelectDevice(const PhantomCore::Action &action);
    // The middleware the game started with: the one that runs.
    [[nodiscard]] const AudioMiddlewareChoice &Running() const noexcept;
    // Saves the middleware of the next start.
    void SelectMiddleware(std::size_t index);
    void SelectOutput(PhantomCore::AudioOutputBackend output);
    void SelectDriver(int index);
    // Lets go of the chosen device: the output's default one.
    void SelectDefaultDriver();
    // The length whose row the list shows as chosen. Where a choice waits for the next start, the saved one. Where it
    // plays at once, the length that plays: the device's own (AudioOwnDspBufferLength) when that was saved or is what
    // opened, else the length the device opened for the saved one.
    [[nodiscard]] std::uint32_t ShownBuffer() const noexcept;
    // The buffer lengths the list offers, in its order: every length of the options, or the device's own
    // (AudioOwnDspBufferLength) and then, longest first, the lengths of the options the device opens as they are
    // asked for, the least it opens, and `shown`.
    [[nodiscard]] std::vector<std::uint32_t> OfferedBuffers(std::uint32_t shown) const;
    // Whether a chosen buffer plays at once instead of waiting for the next start.
    [[nodiscard]] bool BufferAppliesNow() const noexcept;
    // Saves the mixer buffer length of the running middleware, after applying it where it plays at once.
    void SelectBuffer(std::uint32_t length);
    // The latency the output tells now, in whole milliseconds; empty where it tells none.
    [[nodiscard]] std::optional<std::int64_t> Latency() const noexcept;
    // Shows it and remembers what is shown: Update draws it again only when it differs.
    void ShowLatency();
    // The game itself lets go of a device it asked for alone (its window is behind another program's): the shared
    // output plays for the moment, by the game's own choice.
    [[nodiscard]] bool DeviceLetGo() const noexcept;
    // What the audio system plays on and its devices are no longer what the output, driver and buffer rows show.
    [[nodiscard]] bool DeviceRowsStale() const noexcept;
    // The saved output is not the one that plays, by no choice of the game: the engine fell back to another at
    // start, or a device asked for alone could not be held and plays shared.
    [[nodiscard]] bool OutputStandsIn() const noexcept;
    // Saves how music is loaded; the next music loaded uses it.
    void SelectMusicLoading(std::size_t index);
    // What was saved since the start and is read only at the next one: another middleware, or another buffer on a
    // middleware that does not play it at once.
    [[nodiscard]] bool AwaitsRestart() const noexcept;
    // An empty driver keeps the output's default device.
    void RestoreAudio(PhantomCore::AudioOutputBackend output, std::optional<int> driver, std::string &error);
    [[nodiscard]] std::string DriverName(std::optional<int> index) const;
    [[nodiscard]] bool SavedDriverActive(const SavedAudioDriver &saved) const;
    // The saved offset the box shows, and a value the box hands back saved with the footer refreshed.
    [[nodiscard]] double SavedOffset() const;
    void ApplyOffset(double value);
    // Saves the offset when it differs from the saved one (the footer is not refreshed).
    void SaveOffset(std::int32_t offset);

    std::array<OptionsPercentSlider, VolumeSliderCount> volumes_{};
    // Nodes of the options panel's Canvas, which owns them; Shutdown forgets them before the Canvas goes.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> middlewareLabel_, outputLabel_, driverLabel_, bufferLabel_,
        musicLabel_, offsetLabel_, latencyLabel_, latencyValue_, latencyUnit_, clockSyncLabel_, clockSyncSwitch_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> middlewareCombo_, outputCombo_, driverCombo_, bufferCombo_,
        musicCombo_;
    // What the rows of the driver list (after its Default row) and of the buffer list stand for.
    std::vector<PhantomCore::AudioDeviceInfo> drivers_;
    std::vector<std::uint32_t> bufferChoices_;
    std::optional<std::int64_t> shownLatency_;
    // What played when the rows were last shown: the output, the device, the lengths it opens and the one that plays.
    // The audio system changes them by itself (a device held alone that is lost, another default device), and the rows
    // and the notice follow (Update).
    struct ShownDevice
    {
        PhantomCore::AudioOutputBackend output{PhantomCore::AudioOutputBackend::NoSound};
        std::optional<int> driver;
        PhantomCore::AudioBufferLengths lengths;
        std::uint32_t playing{};
    };
    ShownDevice shownDevice_;
    bool shownStandIn_{};
    // The offset box (typing, a drag of 1 ms per Canvas unit, the wheel and Up/Down while it has the keyboard), with
    // its "ms" unit. It saves what it applies and shows the footer's result; a step waiting as the screen goes is
    // saved (OptionsNumberBox).
    OptionsNumberBox offset_;
};

#include "OptionsAudio.h"
#include "OptionsPanelStyle.h"
#include "Presentation/UiKit.h"
#include "Presentation/DisplayText.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

using namespace PhantomCore;

using namespace options_ui;
namespace
{
    constexpr std::array VolumeNames{"Master", "Music", "Effects"};
    // After the drag threshold one Canvas pixel is one millisecond.
    constexpr float OffsetPixelsPerMs = 1.0F;
} // namespace

std::vector<float> OptionsAudio::FieldHeights() const
{
    constexpr float control = FieldHeight(ControlHeight);
    // Volumes, then middleware, output, driver, buffer, music loading and offset.
    return {InlineRowsHeight(VolumeSliderCount), control, control, control, control, control, control};
}

void OptionsAudio::Create()
{
    CreateVolumeControls();
    CreateDeviceControls();
    CreateOffsetControls();
}

void OptionsAudio::CreateVolumeControls()
{
    const std::array<OptionsPercentSlider::Binding, VolumeSliderCount> bindings{
        OptionsPercentSlider::Binding{[](const OptionValues &values) { return values.volumes.master; },
                                      [](OptionValues &values, const int percent) { values.volumes.master = percent; },
                                      "Options.masterVolume", AudioVolumes::MaximumOf(&AudioVolumes::master)},
        OptionsPercentSlider::Binding{[](const OptionValues &values) { return values.volumes.music; },
                                      [](OptionValues &values, const int percent) { values.volumes.music = percent; },
                                      "Options.musicVolume", AudioVolumes::MaximumOf(&AudioVolumes::music),
                                      AudioVolumes::Unity},
        OptionsPercentSlider::Binding{[](const OptionValues &values) { return values.volumes.effects; },
                                      [](OptionValues &values, const int percent) { values.volumes.effects = percent; },
                                      "Options.effectsVolume", AudioVolumes::MaximumOf(&AudioVolumes::effects),
                                      AudioVolumes::Unity}};
    // The three volumes share one block of inline rows to keep the Audio section short.
    const float top = context_.NextInlineRows(VolumeSliderCount);
    for (std::size_t i = 0; i < VolumeSliderCount; ++i)
        volumes_[i].Create(context_, bindings[i], std::string("Options.Volume.") + VolumeNames[i],
                           top + InlineRowHeight * static_cast<float>(i));
}

void OptionsAudio::CreateDeviceControls()
{
    middlewareCombo_ = CreateComboField("Middleware", middlewareLabel_);
    outputCombo_ = CreateComboField("Output", outputLabel_);
    driverCombo_ = CreateComboField("Driver", driverLabel_);
    bufferCombo_ = CreateComboField("Buffer", bufferLabel_);
    musicCombo_ = CreateComboField("MusicLoading", musicLabel_);
    ui_kit::DropdownOf(*middlewareCombo_).SetItems({std::wstring(context_.Texts().Get("Options.middlewareFmod"))});
}

void OptionsAudio::CreateOffsetControls()
{
    // A short number box followed by its unit.
    constexpr float FieldBoxWidth = 112, UnitRoom = 48;
    auto &content = context_.Content();
    const float contentHeight = context_.ContentHeight();
    const float top = context_.NextField(ControlHeight);
    offsetLabel_ = CreateFieldLabel(context_.Fonts(), content, top, "Options.Offset.Label");
    // Whole milliseconds within int32; a drag moves a millisecond per Canvas unit.
    const NumberBoxRange range{std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::max(), 1,
                               0};
    auto look = NumberBoxLook(context_.Theme(), FieldBoxWidth,
                              display_text::UnitOf(context_.Texts().Get(display_text::MillisecondsSuffixKey)));
    look.pixelsPerStep = OffsetPixelsPerMs;
    look.dragThreshold = NumberDragThreshold;
    const Rect box = TopLeft({ContentLeft, top + ControlOffset, FieldBoxWidth, ControlHeight}, contentHeight);
    offset_.Create(context_, {box.x, box.y, FieldBoxWidth + UnitRoom, box.height}, range, std::move(look),
                   "Options.Offset.Input", SavedOffset());
    AddFieldLine(content, box, offset_.Node().ZIndex(), "Options.Offset.Line");
}

void OptionsAudio::Refresh()
{
    RefreshDeviceControls();
    OnVolumesChanged();
    RefreshOffsetControls();
}

void OptionsAudio::OnVolumesChanged()
{
    for (auto &volume : volumes_)
        volume.Refresh(context_);
}

void OptionsAudio::RefreshDeviceControls()
{
    const auto &text = Options(context_.Texts());
    auto &audio = context_.Audio();
    const std::array labels{std::pair{middlewareLabel_.Get(), text.middleware}, std::pair{outputLabel_.Get(),
                                                                                          text.output},
                            std::pair{driverLabel_.Get(), text.driver}, std::pair{bufferLabel_.Get(), text.buffer},
                            std::pair{musicLabel_.Get(), text.musicLoading}};
    for (const auto &[node, value] : labels)
        SetCaption(context_.Fonts(), *node, std::wstring(value));

    auto &output = ui_kit::DropdownOf(*outputCombo_);
    std::vector<std::wstring> names;
    for (auto backend : Outputs)
        names.push_back(OutputName(backend, text));
    output.SetItems(std::move(names));
    const auto requested = std::ranges::find(Outputs, audio.RequestedOutput());
    if (requested != Outputs.end())
        output.SetSelectedIndex(static_cast<std::size_t>(requested - Outputs.begin()));

    names.clear();
    driverIndices_.clear();
    for (const auto &driver : audio.OutputDrivers())
    {
        driverIndices_.push_back(driver.driverIndex);
        names.push_back(std::to_wstring(driver.driverIndex) + L": " + WideText(driver.name));
    }
    auto &driver = ui_kit::DropdownOf(*driverCombo_);
    if (names.empty())
        names.emplace_back(text.noDrivers);
    driver.SetItems(std::move(names));
    driverCombo_->SetEnabled(!driverIndices_.empty());
    const std::optional<int> active = audio.ActiveDriverIndex();
    const auto selected = active ? std::ranges::find(driverIndices_, *active) : driverIndices_.end();
    if (selected != driverIndices_.end())
        driver.SetSelectedIndex(static_cast<std::size_t>(selected - driverIndices_.begin()));

    // The saved buffer, which the running mixer uses only after a restart (Notice says so).
    names.clear();
    for (const auto length : DspBufferLengths)
        names.push_back(std::to_wstring(length) + L" " + std::wstring(text.bufferSamples));
    auto &buffer = ui_kit::DropdownOf(*bufferCombo_);
    buffer.SetItems(std::move(names));
    const auto savedBuffer = std::ranges::find(DspBufferLengths, context_.Settings().Values().dspBufferLength);
    if (savedBuffer != DspBufferLengths.end())
        buffer.SetSelectedIndex(static_cast<std::size_t>(savedBuffer - DspBufferLengths.begin()));

    names.clear();
    for (const auto &choice : MusicLoadingChoices)
        names.emplace_back(choice.value == MusicLoading::DoubleBuffer ? text.musicDoubleBuffer : text.musicWholeFile);
    auto &music = ui_kit::DropdownOf(*musicCombo_);
    music.SetItems(std::move(names));
    const auto savedMusic = std::ranges::find(MusicLoadingChoices, context_.Settings().Values().musicLoading,
                                              &MusicLoadingChoice::value);
    music.SetSelectedIndex(static_cast<std::size_t>(savedMusic - MusicLoadingChoices.begin()));
}

void OptionsAudio::RefreshOffsetControls()
{
    SetCaption(context_.Fonts(), *offsetLabel_, std::wstring(Options(context_.Texts()).globalOffset));
    offset_.Refresh(SavedOffset());
}

std::wstring OptionsAudio::Notice() const
{
    const auto &text = Options(context_.Texts());
    const auto &saved = context_.Settings().Values();
    auto &audio = context_.Audio();
    if (audio.RequestedOutput() != saved.audioOutput)
        return std::wstring(text.outputFallback) + L" " + OutputName(audio.ActiveOutput(), text);
    if (!SavedDriverActive(saved.audioDriver))
        return std::wstring(text.driverUnavailable);
    if (BufferAwaitsRestart())
        return std::wstring(text.bufferRestart);
    return {};
}

// A saved name identifies the driver; without one, a saved number must be the active one.
bool OptionsAudio::SavedDriverActive(const SavedAudioDriver &saved) const
{
    const auto active = context_.Audio().ActiveDriverIndex();
    if (const auto *const named = std::get_if<NamedAudioDriver>(&saved))
        return named->name == DriverName(active);
    if (const auto *const numbered = std::get_if<NumberedAudioDriver>(&saved))
        return numbered->index == active;
    return true;
}

bool OptionsAudio::ProcessAction(const Action &action)
{
    for (auto &volume : volumes_)
        if (volume.ProcessAction(context_, action))
            return true;
    if (const auto handled = offset_.ProcessAction(context_, *this, action))
    {
        if (handled->apply)
            ApplyOffset(*handled->apply);
        return true;
    }
    if (action.Type() != ActionType::SelectionChanged)
        return false;
    return SelectDevice(action);
}

bool OptionsAudio::SelectDevice(const Action &action)
{
    if (action.source == middlewareCombo_->Id())
        return true; // The list has one item: the middleware is chosen in Option.ini.
    const auto selected = action.SelectedIndex();
    if (!selected)
        return false;
    const std::size_t index = *selected;
    if (action.source == outputCombo_->Id() && index < Outputs.size())
        SelectOutput(Outputs[index]);
    else if (action.source == driverCombo_->Id() && index < driverIndices_.size())
        SelectDriver(driverIndices_[index]);
    else if (action.source == bufferCombo_->Id() && index < DspBufferLengths.size())
        SelectBuffer(index);
    else if (action.source == musicCombo_->Id() && index < MusicLoadingChoices.size())
        SelectMusicLoading(index);
    else
        return false;
    context_.RefreshTexts();
    return true;
}

bool OptionsAudio::BufferAwaitsRestart() const noexcept
{
    // The engine took the buffer the game started with. The length the output opened is not compared: an output
    // without the asked length opens the nearest it has, and that is no change waiting for a restart.
    const OptionSettings &settings = context_.Settings();
    return settings.Values().dspBufferLength != settings.LoadedDspBufferLength();
}

void OptionsAudio::SelectBuffer(const std::size_t index)
{
    auto candidate = context_.Settings().Values();
    candidate.dspBufferLength = DspBufferLengths[index];
    static_cast<void>(context_.Save(candidate));
}

void OptionsAudio::SelectMusicLoading(const std::size_t index)
{
    auto candidate = context_.Settings().Values();
    candidate.musicLoading = MusicLoadingChoices[index].value;
    static_cast<void>(context_.Save(candidate));
}

std::string OptionsAudio::DriverName(const std::optional<int> index) const
{
    for (const auto &driver : context_.Audio().OutputDrivers())
        if (driver.driverIndex == index)
            return driver.name;
    return {};
}

void OptionsAudio::RestoreAudio(const AudioOutputBackend output, const std::optional<int> driver, std::string &error)
{
    auto &audio = context_.Audio();
    auto failed = audio.SetOutputBackend(output);
    if (!failed && driver)
        failed = audio.SetOutputDriver(*driver);
    if (failed)
        error += " | Could not restore the previous audio selection: " + *failed;
}

void OptionsAudio::SelectOutput(const AudioOutputBackend output)
{
    auto &audio = context_.Audio();
    const auto previousOutput = audio.RequestedOutput();
    const std::optional<int> previousDriver = audio.ActiveDriverIndex();
    auto candidate = context_.Settings().Values();
    candidate.audioOutput = output;
    const auto failed = audio.SetOutputBackend(output);
    // The status detail says why the switch failed, and nothing once it worked.
    context_.StatusDetail() = failed.value_or(std::string{});
    if (failed)
    {
        RestoreAudio(previousOutput, previousDriver, context_.StatusDetail());
        context_.SetStatus(OptionsStatus::AudioFailed);
        return;
    }
    const std::optional<int> activeDriver = audio.ActiveDriverIndex();
    candidate.audioDriver = MakeSavedAudioDriver(DriverName(activeDriver), activeDriver);
    if (!context_.Save(candidate))
        RestoreAudio(previousOutput, previousDriver, context_.StatusDetail());
}

void OptionsAudio::SelectDriver(const int index)
{
    auto &audio = context_.Audio();
    const std::optional<int> previousDriver = audio.ActiveDriverIndex();
    auto candidate = context_.Settings().Values();
    candidate.audioOutput = audio.RequestedOutput();
    candidate.audioDriver = MakeSavedAudioDriver(DriverName(index), index);
    const auto failed = audio.SetOutputDriver(index);
    context_.StatusDetail() = failed.value_or(std::string{});
    if (failed)
    {
        context_.SetStatus(OptionsStatus::AudioFailed);
        return;
    }
    if (!context_.Save(candidate))
        RestoreAudio(audio.RequestedOutput(), previousDriver, context_.StatusDetail());
}

OptionsPointer OptionsAudio::ProcessPointer(const InputState &, const std::optional<Point>, const NodeId)
{
    for (auto &volume : volumes_)
        if (volume.IsDragging())
            return OptionsPointer::Sliding;
    // The offset box's drag is the engine box's own; it holds the frame while it lasts.
    return offset_.IsDragging() ? OptionsPointer::Sliding : OptionsPointer::Free;
}

bool OptionsAudio::OwnsKeyboard() const noexcept
{
    return offset_.OwnsKeyboard();
}

double OptionsAudio::SavedOffset() const
{
    return static_cast<double>(context_.Settings().Values().globalOffsetMs);
}

void OptionsAudio::ApplyOffset(const double value)
{
    SaveOffset(static_cast<std::int32_t>(std::llround(value)));
    context_.RefreshStatus();
}

void OptionsAudio::SaveOffset(const std::int32_t offset)
{
    if (offset == context_.Settings().Values().globalOffsetMs)
        return;
    auto candidate = context_.Settings().Values();
    candidate.globalOffsetMs = offset;
    static_cast<void>(context_.Save(candidate));
}

void OptionsAudio::HandleKey(std::uint16_t)
{
}

// Another keyboard edit starts (or the drawer closes): steps already taken are saved, then the offset box shows the
// saved value again and gives its focus up.
void OptionsAudio::CancelKeyboardEdit()
{
    if (const auto pending = offset_.TakePending())
        ApplyOffset(*pending);
    offset_.EndEdit(SavedOffset());
}

void OptionsAudio::AppendCombos(std::vector<Visual2DNode *> &combos) const
{
    combos.insert(combos.end(), {middlewareCombo_.Get(), outputCombo_.Get(), driverCombo_.Get(), bufferCombo_.Get(),
                                 musicCombo_.Get()});
}


void OptionsAudio::Shutdown() noexcept
{
    for (auto &volume : volumes_)
        volume.Shutdown();
    middlewareLabel_.Reset();
    outputLabel_.Reset();
    driverLabel_.Reset();
    bufferLabel_.Reset();
    musicLabel_.Reset();
    middlewareCombo_.Reset();
    outputCombo_.Reset();
    driverCombo_.Reset();
    bufferCombo_.Reset();
    musicCombo_.Reset();
    driverIndices_.clear();
    // A step the box still waited to save (the screen went with the keyboard on it) is saved now, without drawing.
    if (const auto pending = offset_.TakePending())
        SaveOffset(static_cast<std::int32_t>(std::llround(*pending)));
    offset_.Shutdown();
    offsetLabel_.Reset();
}

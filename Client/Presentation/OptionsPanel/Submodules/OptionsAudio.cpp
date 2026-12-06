#include "OptionsAudio.h"
#include "OptionsPanelStyle.h"
#include "Presentation/UiKit.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

using namespace PhantomCore;

using namespace options_ui;
namespace
{
    constexpr std::array VolumeNames{"Master", "Music", "Effects"};
    // A press must move this far before it becomes a drag; then one Canvas pixel is one millisecond.
    constexpr float OffsetDragThreshold = 4.0F, OffsetPixelsPerMs = 1.0F;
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
                                      "Options.masterVolume"},
        OptionsPercentSlider::Binding{[](const OptionValues &values) { return values.volumes.music; },
                                      [](OptionValues &values, const int percent) { values.volumes.music = percent; },
                                      "Options.musicVolume"},
        OptionsPercentSlider::Binding{[](const OptionValues &values) { return values.volumes.effects; },
                                      [](OptionValues &values, const int percent) { values.volumes.effects = percent; },
                                      "Options.effectsVolume"}};
    // The three volumes share one block of inline rows to keep the Audio section short.
    const float top = context_.NextInlineRows(VolumeSliderCount);
    for (std::size_t i = 0; i < VolumeSliderCount; ++i)
        volumes_[i].Create(context_, bindings[i], std::string("Options.Volume.") + VolumeNames[i],
                           top + InlineRowHeight * static_cast<float>(i));
}

void OptionsAudio::CreateDeviceControls()
{
    middlewareCombo_ = &CreateComboField("Middleware", middlewareLabel_);
    outputCombo_ = &CreateComboField("Output", outputLabel_);
    driverCombo_ = &CreateComboField("Driver", driverLabel_);
    bufferCombo_ = &CreateComboField("Buffer", bufferLabel_);
    musicCombo_ = &CreateComboField("MusicLoading", musicLabel_);
    ui_kit::DropdownOf(*middlewareCombo_).SetItems({std::wstring(context_.Texts().Get("Options.middlewareFmod"))});
}

void OptionsAudio::CreateOffsetControls()
{
    // A short number box followed by its unit.
    constexpr float FieldBoxWidth = 112, UnitRoom = 48;
    auto &content = context_.Content();
    const float contentHeight = context_.ContentHeight();
    const float top = context_.NextField(ControlHeight);
    offsetLabel_ = &CreateFieldLabel(context_.Fonts(), content, top, "Options.Offset.Label");
    // Whole milliseconds within int32; a drag moves a millisecond per Canvas unit.
    const NumberBoxRange range{std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::max(), 1, 0};
    auto look = NumberBoxLook(context_.Theme(), FieldBoxWidth, L"ms");
    look.pixelsPerStep = OffsetPixelsPerMs;
    look.dragThreshold = OffsetDragThreshold;
    const Rect box = TopLeft({ContentLeft, top + ControlOffset, FieldBoxWidth, ControlHeight}, contentHeight);
    offsetBox_ = &CreateNumberBox(content, {box.x, box.y, FieldBoxWidth + UnitRoom, box.height}, range,
                                  context_.Settings().Values().globalOffsetMs, std::move(look), "Options.Offset.Input");
    AddFieldLine(content, box, offsetBox_->ZIndex(), "Options.Offset.Line");
}

void OptionsAudio::Refresh()
{
    RefreshDeviceControls();
    for (auto &volume : volumes_)
        volume.Refresh(context_);
    RefreshOffsetControls();
}

void OptionsAudio::RefreshDeviceControls()
{
    const auto &text = Options(context_.Texts());
    auto &audio = context_.Audio();
    const std::array labels{std::pair{middlewareLabel_, text.middleware}, std::pair{outputLabel_, text.output},
                            std::pair{driverLabel_, text.driver}, std::pair{bufferLabel_, text.buffer},
                            std::pair{musicLabel_, text.musicLoading}};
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
    // Typing or a drag shows its own text until it is saved or given up.
    auto &box = OffsetBox();
    if (!box.IsEditing() && !box.IsDragging())
        box.SetValue(context_.Settings().Values().globalOffsetMs);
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
    if (ProcessOffsetAction(action))
        return true;
    if (action.Type() != ActionType::SelectionChanged)
        return false;
    return SelectDevice(action);
}

bool OptionsAudio::SelectDevice(const Action &action)
{
    if (action.source == middlewareCombo_->Id())
        return true; // FMOD is the sole installed middleware.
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
    // A backend that reports no buffer (none, or a test double) cannot be compared.
    const auto running = context_.Audio().DspBufferLength();
    return running != 0 && running != context_.Settings().Values().dspBufferLength;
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
    std::string restorationError;
    if (!audio.SetOutputBackend(output, restorationError) ||
        (driver && !audio.SetOutputDriver(*driver, restorationError)))
        error += " | Could not restore the previous audio selection: " + restorationError;
}

void OptionsAudio::SelectOutput(const AudioOutputBackend output)
{
    auto &audio = context_.Audio();
    const auto previousOutput = audio.RequestedOutput();
    const std::optional<int> previousDriver = audio.ActiveDriverIndex();
    auto candidate = context_.Settings().Values();
    candidate.audioOutput = output;
    if (!audio.SetOutputBackend(output, context_.StatusDetail()))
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
    if (!audio.SetOutputDriver(index, context_.StatusDetail()))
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
    return OffsetBox().IsDragging() ? OptionsPointer::Sliding : OptionsPointer::Free;
}

NumberBoxComponent &OptionsAudio::OffsetBox() const
{
    return RequireComponent<NumberBoxComponent>(*offsetBox_);
}

bool OptionsAudio::OwnsKeyboard() const noexcept
{
    const auto *box = offsetBox_ != nullptr ? offsetBox_->GetComponent<NumberBoxComponent>() : nullptr;
    return box != nullptr && box->IsEditing();
}

bool OptionsAudio::ProcessOffsetAction(const Action &action)
{
    if (offsetBox_ == nullptr || action.source != offsetBox_->Id())
        return false;
    const auto type = action.Type();
    if (type == ActionType::ValueChanged)
        context_.CollapseCombos();
    else if (action.FocusGained() == true)
        context_.CancelOtherKeyboardEdits(*this); // A position number being typed ends; the keys are this box's.
    else if (action.FocusGained() == false)
        ShowSavedPendingOffset();
    if (type != ActionType::ValueCommitted)
        return true;
    // The box keeps the value within int32 and whole.
    const auto value = static_cast<std::int32_t>(std::llround(action.Value().value_or(0.0)));
    if (OffsetBox().IsEditing())
    {
        pendingOffset_ = value;
        return true;
    }
    pendingOffset_.reset();
    SaveOffset(value);
    context_.RefreshStatus();
    return true;
}

void OptionsAudio::SaveOffset(const std::int32_t offset)
{
    if (offset == context_.Settings().Values().globalOffsetMs)
        return;
    auto candidate = context_.Settings().Values();
    candidate.globalOffsetMs = offset;
    static_cast<void>(context_.Save(candidate));
}

bool OptionsAudio::SavePendingOffset()
{
    const std::optional<std::int32_t> pending = std::exchange(pendingOffset_, std::nullopt);
    if (!pending)
        return false;
    SaveOffset(*pending);
    return true;
}

void OptionsAudio::ShowSavedPendingOffset()
{
    const bool saved = SavePendingOffset();
    if (saved)
        context_.RefreshStatus();
}

void OptionsAudio::OnClosed()
{
    ShowSavedPendingOffset();
}

void OptionsAudio::HandleKey(std::uint16_t)
{
}

// Another keyboard edit starts: the offset box shows the saved value again and gives its focus up.
void OptionsAudio::CancelKeyboardEdit()
{
    if (offsetBox_ == nullptr)
        return;
    // Steps already taken stay: they are saved (the footer shows how) before the box shows the saved value again.
    ShowSavedPendingOffset();
    OffsetBox().SetValue(context_.Settings().Values().globalOffsetMs);
    OffsetBox().ReleaseFocus();
}

void OptionsAudio::AppendCombos(std::vector<Visual2DNode *> &combos) const
{
    combos.insert(combos.end(), {middlewareCombo_, outputCombo_, driverCombo_, bufferCombo_, musicCombo_});
}


void OptionsAudio::Shutdown() noexcept
{
    for (auto &volume : volumes_)
        volume.Shutdown();
    middlewareLabel_ = outputLabel_ = driverLabel_ = bufferLabel_ = musicLabel_ = nullptr;
    middlewareCombo_ = outputCombo_ = driverCombo_ = bufferCombo_ = musicCombo_ = nullptr;
    driverIndices_.clear();
    // A step the box still waited to save (the screen went with the keyboard on it) is saved now; a failed save
    // is reported by OptionSettings::Save's result, not by an exception.
    static_cast<void>(SavePendingOffset());
    offsetLabel_ = offsetBox_ = nullptr;
}

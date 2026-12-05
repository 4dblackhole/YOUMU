#include "OptionsAudio.h"
#include "OptionsPanelStyle.h"
#include "Presentation/UiKit.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>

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
    constexpr float FieldBoxWidth = 112;
    auto &content = context_.Content();
    const float contentHeight = context_.ContentHeight();
    const float top = context_.NextField(ControlHeight);
    offsetLabel_ = &CreateFieldLabel(context_.Fonts(), content, top, "Options.Offset.Label");
    offsetField_ = &CreateButton(content, TopLeft({ContentLeft, top + ControlOffset, FieldBoxWidth, ControlHeight}, contentHeight),
                                 L"", "Options.Offset.Field");
    StyleFieldButton(context_.Fonts(), *offsetField_, true);
    offsetInput_ = &ui_kit::FormField(context_.Theme(), *offsetField_, {0, 0, FieldBoxWidth, ControlHeight}, true,
                                      "Options.Offset.Input");
    OffsetInput().SetScrub(NumberScrub{1.0 / OffsetPixelsPerMs, std::numeric_limits<std::int32_t>::min(),
                                       std::numeric_limits<std::int32_t>::max(), OffsetDragThreshold});
    // Enter saves the offset and ends the typing, as the position fields do.
    OffsetInput().SetSubmitReleasesFocus(true);
    AddFieldLine(content, *offsetField_, "Options.Offset.Line");
    offsetUnit_ = &CreateCaption(context_.Fonts(), content, {ContentLeft + FieldBoxWidth + 8, top + ControlOffset, 40, ControlHeight}, 13, 400,
                                 ui_colors::theme::Caption, "Options.Offset.Unit");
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
    SetCaption(context_.Fonts(), *offsetUnit_, L"ms");
    // Typing or a drag shows its own text until it is saved or given up.
    auto &input = OffsetInput();
    if (!input.HasKeyboardFocus() && !input.IsScrubbing())
        input.SetText(std::to_wstring(context_.Settings().Values().globalOffsetMs));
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
    // The offset field's drag is the engine field's own (NumberScrub); it holds the frame while it lasts.
    return OffsetInput().IsScrubbing() ? OptionsPointer::Sliding : OptionsPointer::Free;
}

TextFieldComponent &OptionsAudio::OffsetInput() const
{
    return RequireComponent<TextFieldComponent>(*offsetInput_);
}

bool OptionsAudio::OwnsKeyboard() const noexcept
{
    const auto *input = offsetInput_ != nullptr ? offsetInput_->GetComponent<TextFieldComponent>() : nullptr;
    return input != nullptr && input->HasKeyboardFocus();
}

bool OptionsAudio::ProcessOffsetAction(const Action &action)
{
    if (offsetInput_ == nullptr || action.source != offsetInput_->Id())
        return false;
    const auto type = action.Type();
    if (type == ActionType::ValueChanged)
        context_.CollapseCombos();
    else if (type == ActionType::TextCanceled)
        RefreshOffsetControls();
    else if (type == ActionType::TextSubmitted || type == ActionType::ValueCommitted)
        ApplyOffset();
    else if (action.FocusGained() == false)
        ApplyOffset();
    else if (action.FocusGained() == true)
        context_.CancelOtherKeyboardEdits(*this); // A position number being typed ends; the keys are this field's.
    return true;
}

void OptionsAudio::HandleKey(std::uint16_t)
{
}

// The field's text becomes the offset when it is an integer within int32; otherwise the saved one comes back with
// an error. An unchanged offset saves nothing.
void OptionsAudio::ApplyOffset()
{
    const std::wstring_view text = OffsetInput().Text();
    std::string draft;
    draft.reserve(text.size());
    for (const auto character : text)
        draft.push_back(static_cast<char>(character)); // The field takes digits, '.' and '-' only.
    std::int32_t value{};
    const auto parsed = std::from_chars(draft.data(), draft.data() + draft.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != draft.data() + draft.size())
    {
        context_.SetStatus(OptionsStatus::InvalidInput);
        context_.StatusDetail() = "Offset must be an integer number of milliseconds within int32 range.";
    }
    else if (value != context_.Settings().Values().globalOffsetMs)
    {
        auto candidate = context_.Settings().Values();
        candidate.globalOffsetMs = value;
        static_cast<void>(context_.Save(candidate));
    }
    if (!OffsetInput().HasKeyboardFocus())
        RefreshOffsetControls();
    context_.RefreshStatus();
}

// Another keyboard edit starts: the offset field shows the saved value again and gives its focus up.
void OptionsAudio::CancelKeyboardEdit()
{
    if (offsetInput_ == nullptr)
        return;
    OffsetInput().SetText(std::to_wstring(context_.Settings().Values().globalOffsetMs));
    OffsetInput().ReleaseFocus();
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
    offsetLabel_ = offsetField_ = offsetInput_ = offsetUnit_ = nullptr;
}

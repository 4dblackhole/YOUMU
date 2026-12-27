#include "OptionsAudio.h"
#include "OptionsPanelStyle.h"
#include "Presentation/UiKit.h"
#include "Presentation/DisplayText.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>

using namespace PhantomCore;

using namespace options_ui;
namespace
{
    constexpr std::array VolumeNames{"Master", "Music", "Effects"};
    // After the drag threshold one Canvas pixel is one millisecond.
    constexpr float OffsetPixelsPerMs = 1.0F;
    // The latency beside the offset: where its column begins, how far one digit of its number reaches, and the room
    // between the number and its unit.
    constexpr float LatencyLeft = 188, LatencyWidth = 120, LatencyDigitAdvance = 8, LatencyUnitGap = 11;
    constexpr double MillisecondsPerSecond = 1000.0;
    // The Strict clock sync row: its switch with ON or OFF after the track, at the field's right end, and how much
    // of its label's colour stays while the audio system cannot do it (the switch's own share while disabled).
    constexpr float ClockSyncSwitchWidth = 84, ClockSyncDisabledAlpha = .4F;

    // The same row of the driver list: the device's number and the name the row shows.
    [[nodiscard]] bool SameDriver(const AudioDeviceInfo &left, const AudioDeviceInfo &right) noexcept
    {
        return left.driverIndex == right.driverIndex && left.name == right.name;
    }

    [[nodiscard]] bool SameLengths(const AudioBufferLengths &left, const AudioBufferLengths &right) noexcept
    {
        if (left.own != right.own || left.least != right.least)
            return false;
        return left.most == right.most && left.step == right.step;
    }
} // namespace

std::vector<float> OptionsAudio::FieldHeights() const
{
    constexpr float control = FieldHeight(ControlHeight);
    // Volumes, then middleware, output, driver, buffer, the Strict clock sync row, music loading and offset.
    return {InlineRowsHeight(VolumeSliderCount), control, control, control, control, InlineRowsHeight(1), control, control};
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
    CreateClockSyncControls();
    musicCombo_ = CreateComboField("MusicLoading", musicLabel_);
}

void OptionsAudio::CreateClockSyncControls()
{
    auto &content = context_.Content();
    const float contentHeight = context_.ContentHeight();
    const float top = context_.NextInlineRows(1);
    clockSyncLabel_ = CreateCaption(context_.Fonts(), content, {ContentLeft, top, FieldWidth - ClockSyncSwitchWidth, InlineRowHeight},
                                    13, 600, LabelColor, "Options.ClockSync.Label");
    // The row's switch look, with its caption dimmed like the track while it is disabled.
    SwitchStyle look = context_.Theme().RowSwitch();
    look.disabledCaption.reset();
    const Rect bounds{ContentLeft + FieldWidth - ClockSyncSwitchWidth, top, ClockSyncSwitchWidth, InlineRowHeight};
    clockSyncSwitch_ = ui_kit::Switch(look, content, TopLeft(bounds, contentHeight), "Options.ClockSync.Switch");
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

    // The latency: a caption and, where the offset box has its number, a number with its unit. Nothing to press.
    const float left = ContentLeft + LatencyLeft;
    latencyLabel_ = CreateCaption(context_.Fonts(), content, {left, top, LatencyWidth, LabelHeight}, 13, 600, LabelColor,
                                  "Options.Latency.Label");
    const Rect value{left, top + ControlOffset, LatencyWidth, ControlHeight};
    latencyValue_ = CreateLabel(content, TopLeft(value, contentHeight), L"", "Options.Latency.Value");
    StyleNumber(context_.Fonts(), ui_node::Require<TextVisualComponent>(*latencyValue_), 15, 700, HeadingColor,
                TextAlignment::Leading, false);
    latencyUnit_ = CreateLabel(content, TopLeft(value, contentHeight), L"", "Options.Latency.Unit");
    StyleCaption(context_.Fonts(), ui_node::Require<TextVisualComponent>(*latencyUnit_), 13, 400, ui_colors::theme::Caption);
}

void OptionsAudio::Refresh()
{
    RefreshDeviceControls();
    RefreshClockSync();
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
    shownDevice_ = {context_.Audio().ActiveOutput(), context_.Audio().ActiveDriverIndex(),
                    context_.Audio().DspBufferLengths(), context_.Audio().DspBufferLength()};
    shownStandIn_ = OutputStandsIn();
    const auto &text = Options(context_.Texts());
    auto &audio = context_.Audio();
    const std::array labels{std::pair{middlewareLabel_.Get(), text.middleware}, std::pair{outputLabel_.Get(),
                                                                                          text.output},
                            std::pair{driverLabel_.Get(), text.driver}, std::pair{bufferLabel_.Get(), text.buffer},
                            std::pair{musicLabel_.Get(), text.musicLoading}};
    for (const auto &[node, value] : labels)
        SetCaption(context_.Fonts(), *node, std::wstring(value));

    // The middleware of the next start; every row below is of the one that runs.
    const OptionValues &saved = context_.Settings().Values();
    std::vector<std::wstring> names;
    for (const AudioMiddlewareChoice &choice : AudioMiddlewareChoices)
        names.emplace_back(context_.Texts().Get(choice.textKey));
    auto &middleware = ui_kit::DropdownOf(*middlewareCombo_);
    middleware.SetItems(std::move(names));
    middleware.SetSelectedIndex(static_cast<std::size_t>(saved.audioMiddleware));

    const auto outputs = Running().outputs;
    auto &output = ui_kit::DropdownOf(*outputCombo_);
    names.clear();
    for (auto backend : outputs)
        names.push_back(OutputName(backend, text));
    output.SetItems(std::move(names));
    // The output asked for; on a middleware that has not that one, the output that plays.
    auto shown = std::ranges::find(outputs, audio.RequestedOutput());
    if (shown == outputs.end())
        shown = std::ranges::find(outputs, audio.ActiveOutput());
    if (shown != outputs.end())
        output.SetSelectedIndex(static_cast<std::size_t>(shown - outputs.begin()));

    // The default device first, then the devices by name: their numbers change between runs.
    names.clear();
    drivers_ = audio.OutputDrivers();
    for (const auto &driver : drivers_)
        names.push_back(WideText(driver.name));
    names.insert(names.begin(), std::wstring(drivers_.empty() ? text.noDrivers : text.deviceDefault));
    auto &driver = ui_kit::DropdownOf(*driverCombo_);
    driver.SetItems(std::move(names));
    driverCombo_->SetEnabled(!drivers_.empty());
    // The Default row while no device is chosen, else the device that plays.
    const std::optional<int> active = audio.ActiveDriverIndex();
    const auto playing = active ? std::ranges::find(drivers_, *active, &AudioDeviceInfo::driverIndex) : drivers_.end();
    if (std::holds_alternative<DefaultAudioDriver>(saved.audioDriver) || playing == drivers_.end())
        driver.SetSelectedIndex(0);
    else
        driver.SetSelectedIndex(static_cast<std::size_t>(playing - drivers_.begin()) + 1);

    // The buffer of the running middleware. Where it does not play at once the mixer uses the saved one only after a
    // restart (Notice says so).
    const std::uint32_t shownBuffer = ShownBuffer();
    bufferChoices_ = OfferedBuffers(shownBuffer);
    names.clear();
    for (const auto length : bufferChoices_)
        names.push_back(length == AudioOwnDspBufferLength
                            ? std::wstring(text.deviceDefault)
                            : std::to_wstring(length) + L" " + std::wstring(text.bufferSamples));
    auto &buffer = ui_kit::DropdownOf(*bufferCombo_);
    buffer.SetItems(std::move(names));
    auto shownRow = std::ranges::find(bufferChoices_, shownBuffer);
    if (shownRow == bufferChoices_.end())
        shownRow = bufferChoices_.begin();
    buffer.SetSelectedIndex(static_cast<std::size_t>(shownRow - bufferChoices_.begin()));

    names.clear();
    for (const auto &choice : MusicLoadingChoices)
        names.emplace_back(choice.value == MusicLoading::DoubleBuffer ? text.musicDoubleBuffer : text.musicWholeFile);
    auto &music = ui_kit::DropdownOf(*musicCombo_);
    music.SetItems(std::move(names));
    const auto savedMusic = std::ranges::find(MusicLoadingChoices, context_.Settings().Values().musicLoading,
                                              &MusicLoadingChoice::value);
    music.SetSelectedIndex(static_cast<std::size_t>(savedMusic - MusicLoadingChoices.begin()));
}

// The saved choice; on an audio system that cannot correct its clock the row is dimmed and takes no click.
void OptionsAudio::RefreshClockSync()
{
    const auto &text = Options(context_.Texts());
    const bool on = context_.Settings().Values().strictClockSync;
    const bool supported = context_.Audio().SupportsClockCorrection();
    SetCaption(context_.Fonts(), *clockSyncLabel_, std::wstring(text.strictClockSync));
    Color label = LabelColor;
    if (!supported)
        label.alpha *= ClockSyncDisabledAlpha;
    ui_node::Require<TextVisualComponent>(*clockSyncLabel_).SetTextColor(label);
    ui_kit::SwitchOf(*clockSyncSwitch_).SetCaption(std::wstring(on ? text.switchOn : text.switchOff));
    ui_kit::ShowSwitch(*clockSyncSwitch_, on, supported);
}

void OptionsAudio::SelectClockSync(const bool on)
{
    const auto failed = context_.Audio().SetClockCorrection(on);
    context_.StatusDetail() = failed.value_or(std::string{});
    if (failed)
    {
        context_.SetStatus(OptionsStatus::AudioFailed);
        return;
    }
    auto candidate = context_.Settings().Values();
    candidate.strictClockSync = on;
    if (context_.Save(candidate))
        return;
    if (const auto unrestored = context_.Audio().SetClockCorrection(!on))
        context_.StatusDetail() += " | Could not restore the previous clock sync: " + *unrestored;
}

void OptionsAudio::RefreshOffsetControls()
{
    SetCaption(context_.Fonts(), *offsetLabel_, std::wstring(Options(context_.Texts()).globalOffset));
    offset_.Refresh(SavedOffset());
    SetCaption(context_.Fonts(), *latencyLabel_, std::wstring(Options(context_.Texts()).latency));
    ShowLatency();
}

// From a block being mixed to its being heard, as the output said last. It is shown and used for nothing.
std::optional<std::int64_t> OptionsAudio::Latency() const noexcept
{
    const AudioClockSnapshot clock = context_.Audio().CaptureClockSnapshot();
    if (clock.outputLatencyFrames == 0 || clock.sampleRate <= 0)
        return std::nullopt;
    return std::llround(clock.outputLatencyFrames * MillisecondsPerSecond / clock.sampleRate);
}

// An output that tells no latency (FMOD) shows the text table's dash without a unit.
void OptionsAudio::ShowLatency()
{
    shownLatency_ = Latency();
    std::wstring number = shownLatency_ ? std::to_wstring(*shownLatency_)
                                        : std::wstring(Options(context_.Texts()).latencyNone);
    const float unitLeft = static_cast<float>(number.size()) * LatencyDigitAdvance + LatencyUnitGap;
    ui_node::Require<TextVisualComponent>(*latencyValue_).SetText(std::move(number));
    auto &unit = ui_node::Require<TextVisualComponent>(*latencyUnit_);
    unit.SetText(shownLatency_ ? display_text::UnitOf(context_.Texts().Get(display_text::MillisecondsSuffixKey))
                               : std::wstring{});
    const Size size = latencyUnit_->NodeSize();
    unit.SetContentBounds({unitLeft, 0, size.width - unitLeft, size.height});
}

// The audio system goes to another output or device by itself, and the output tells its latency by itself: right
// after another buffer or device it still tells the old one, and it settles a moment later. Only what differs from
// what is shown is drawn again.
void OptionsAudio::Update()
{
    // While the game itself lets go of the device the rows stay those of the device as it is held: the shared output's
    // buffers are not the ones a choice would open. What changed meanwhile is shown once the device is held again.
    const bool rowsStale = !DeviceLetGo() && DeviceRowsStale();
    if (rowsStale || OutputStandsIn() != shownStandIn_)
        context_.RefreshTexts();
    if (Latency() != shownLatency_)
        ShowLatency();
}

bool OptionsAudio::DeviceRowsStale() const noexcept
{
    auto &audio = context_.Audio();
    if (audio.ActiveOutput() != shownDevice_.output || audio.ActiveDriverIndex() != shownDevice_.driver)
        return true;
    if (audio.DspBufferLength() != shownDevice_.playing || !SameLengths(audio.DspBufferLengths(), shownDevice_.lengths))
        return true;
    return !std::ranges::equal(audio.OutputDrivers(), drivers_, &SameDriver);
}

bool OptionsAudio::DeviceLetGo() const noexcept
{
    auto &audio = context_.Audio();
    const AudioOutputBackend saved = context_.Settings().Values().audioOutput;
    if (saved != AudioOutputBackend::WasapiExclusive || audio.RequestedOutput() != saved)
        return false;
    return !audio.ExclusiveOutputHeld();
}

bool OptionsAudio::OutputStandsIn() const noexcept
{
    auto &audio = context_.Audio();
    const AudioOutputBackend saved = context_.Settings().Values().audioOutput;
    if (audio.RequestedOutput() != saved)
        return true;
    if (saved != AudioOutputBackend::WasapiExclusive)
        return false;
    // While the game itself lets go of the device the shared output plays by the game's own choice and nothing new is
    // known: the notice stays as it was, so that a device that cannot be held does not make it come and go with the
    // window.
    if (DeviceLetGo())
        return shownStandIn_;
    return audio.ActiveOutput() != AudioOutputBackend::WasapiExclusive;
}

const AudioMiddlewareChoice &OptionsAudio::Running() const noexcept
{
    return ChoiceOf(context_.Settings().LoadedMiddleware());
}

std::uint32_t OptionsAudio::ShownBuffer() const noexcept
{
    auto &audio = context_.Audio();
    const std::uint32_t saved = context_.Settings().Values().BufferLengthOf(Running().value);
    if (!BufferAppliesNow() || saved == AudioOwnDspBufferLength)
        return saved;
    const std::uint32_t playing = audio.DspBufferLength();
    return playing == audio.DspBufferLengths().own ? AudioOwnDspBufferLength : playing;
}

std::vector<std::uint32_t> OptionsAudio::OfferedBuffers(const std::uint32_t shown) const
{
    if (!Running().deviceBuffers)
        return {DspBufferLengths.begin(), DspBufferLengths.end()};
    const AudioBufferLengths lengths = context_.Audio().DspBufferLengths();
    std::vector<std::uint32_t> offered{shown};
    for (const std::uint32_t length : DspBufferLengths)
        if (lengths.Opens(length))
            offered.push_back(length);
    // An output that takes any length (no device plays) names no least of its own.
    if (lengths.least != AudioBufferLengths{}.least)
        offered.push_back(lengths.least);
    // Longest first and each once, under the device's own, which is the Default row and no number.
    std::erase_if(offered, [&lengths](const std::uint32_t length) {
        return length == lengths.own || length == AudioOwnDspBufferLength;
    });
    std::ranges::sort(offered, std::greater{});
    const auto repeated = std::ranges::unique(offered);
    offered.erase(repeated.begin(), repeated.end());
    offered.insert(offered.begin(), AudioOwnDspBufferLength);
    return offered;
}

bool OptionsAudio::BufferAppliesNow() const noexcept
{
    return Running().deviceBuffers && context_.Audio().ChangesDspBufferWhilePlaying();
}

std::wstring OptionsAudio::Notice() const
{
    const auto &text = Options(context_.Texts());
    const auto &saved = context_.Settings().Values();
    auto &audio = context_.Audio();
    if (OutputStandsIn())
        return std::wstring(text.outputFallback) + L" " + OutputName(audio.ActiveOutput(), text);
    if (!SavedDriverActive(saved.audioDriver))
        return std::wstring(text.driverUnavailable);
    if (AwaitsRestart())
        return std::wstring(text.audioRestart);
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
    // The switch turned itself over and reports what it shows now; a refused change is shown back by the refresh.
    const bool clockSync = action.Type() == ActionType::ValueCommitted && action.source == clockSyncSwitch_->Id();
    if (clockSync)
    {
        SelectClockSync(action.Value().value_or(0.0) != 0.0);
        context_.RefreshTexts();
        return true;
    }
    if (action.Type() != ActionType::SelectionChanged)
        return false;
    return SelectDevice(action);
}

bool OptionsAudio::SelectDevice(const Action &action)
{
    const auto selected = action.SelectedIndex();
    if (!selected)
        return false;
    const std::size_t index = *selected;
    const auto outputs = Running().outputs;
    if (action.source == middlewareCombo_->Id() && index < AudioMiddlewareChoices.size())
        SelectMiddleware(index);
    else if (action.source == outputCombo_->Id() && index < outputs.size())
        SelectOutput(outputs[index]);
    else if (action.source == driverCombo_->Id() && index == 0)
        SelectDefaultDriver();
    else if (action.source == driverCombo_->Id() && index <= drivers_.size())
        SelectDriver(drivers_[index - 1].driverIndex);
    else if (action.source == bufferCombo_->Id() && index < bufferChoices_.size())
        SelectBuffer(bufferChoices_[index]);
    else if (action.source == musicCombo_->Id() && index < MusicLoadingChoices.size())
        SelectMusicLoading(index);
    else
        return false;
    context_.RefreshTexts();
    return true;
}

bool OptionsAudio::AwaitsRestart() const noexcept
{
    // The engine took the buffer the game started with. The length the output opened is not compared: an output
    // without the asked length opens the nearest it has, and that is no change waiting for a restart.
    const OptionSettings &settings = context_.Settings();
    if (settings.Values().audioMiddleware != settings.LoadedMiddleware())
        return true;
    return !BufferAppliesNow() && settings.Values().BufferLengthOf(Running().value) != settings.LoadedBufferLength();
}

void OptionsAudio::SelectMiddleware(const std::size_t index)
{
    auto candidate = context_.Settings().Values();
    candidate.audioMiddleware = AudioMiddlewareChoices[index].value;
    static_cast<void>(context_.Save(candidate));
}

void OptionsAudio::SelectBuffer(const std::uint32_t length)
{
    auto &audio = context_.Audio();
    const AudioMiddleware middleware = Running().value;
    auto candidate = context_.Settings().Values();
    const std::uint32_t previous = candidate.BufferLengthOf(middleware);
    candidate.SetBufferLengthOf(middleware, length);
    if (!BufferAppliesNow())
    {
        static_cast<void>(context_.Save(candidate));
        return;
    }
    const auto failed = audio.SetDspBufferSize(length, audio.DspBufferCount());
    context_.StatusDetail() = failed.value_or(std::string{});
    if (failed)
    {
        context_.SetStatus(OptionsStatus::AudioFailed);
        return;
    }
    if (context_.Save(candidate))
        return;
    if (const auto unrestored = audio.SetDspBufferSize(previous, audio.DspBufferCount()))
        context_.StatusDetail() += " | Could not restore the previous audio buffer: " + *unrestored;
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
    // No device was chosen: the new output's default one stays unchosen. Else the device that plays now is the choice.
    const std::optional<int> activeDriver = audio.ActiveDriverIndex();
    if (!std::holds_alternative<DefaultAudioDriver>(candidate.audioDriver))
        candidate.audioDriver = MakeSavedAudioDriver(DriverName(activeDriver), activeDriver);
    if (!context_.Save(candidate))
        RestoreAudio(previousOutput, previousDriver, context_.StatusDetail());
}

void OptionsAudio::SelectDefaultDriver()
{
    auto &audio = context_.Audio();
    const std::optional<int> previousDriver = audio.ActiveDriverIndex();
    auto candidate = context_.Settings().Values();
    candidate.audioOutput = audio.RequestedOutput();
    candidate.audioDriver = DefaultAudioDriver{};
    const auto failed = audio.UseDefaultOutputDriver();
    context_.StatusDetail() = failed.value_or(std::string{});
    if (failed)
    {
        context_.SetStatus(OptionsStatus::AudioFailed);
        return;
    }
    if (!context_.Save(candidate))
        RestoreAudio(audio.RequestedOutput(), previousDriver, context_.StatusDetail());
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
    drivers_.clear();
    // A step the box still waited to save (the screen went with the keyboard on it) is saved now, without drawing.
    if (const auto pending = offset_.TakePending())
        SaveOffset(static_cast<std::int32_t>(std::llround(*pending)));
    offset_.Shutdown();
    offsetLabel_.Reset();
}

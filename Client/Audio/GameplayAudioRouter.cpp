#include "GameplayAudioRouter.h"
#include "AudioEffectValues.h"
#include "PlaybackStop.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <utility>
#include <iterator>

using namespace PhantomCore;

namespace
{
// The buses the router makes. Their names are string literals, so the restart gate can keep one.
constexpr std::array<std::string_view, 5> BusNames{
    "Music",
    "HitSound",
    "TickSound",
    "UserInputFeedback",
    "UI"};
// The entry of BusNames with this text; empty for a name that is not one.
[[nodiscard]] std::string_view BusNameEntry(const std::string_view name) noexcept
{
    const auto found = std::ranges::find(BusNames, name);
    return found != BusNames.end() ? *found : std::string_view{};
}

// The bus effect each automation command drives; commands not listed are not bus effects.
constexpr std::array<std::pair<EffectCommandType, AudioEffectType>, 3> BusEffects{{
    {EffectCommandType::ReverbSend, AudioEffectType::Reverb},
    {EffectCommandType::LowPassCutoff, AudioEffectType::LowPass},
    {EffectCommandType::HighPassCutoff, AudioEffectType::HighPass},
}};
std::optional<AudioEffectType> EffectTypeOf(const EffectCommandType command) noexcept
{
    for (const auto &[from, effect] : BusEffects)
        if (from == command)
            return effect;
    return std::nullopt;
}

// The engine can fail without a message (a clip factory that gives nothing back); the caller still gets a reason.
[[nodiscard]] std::string ReasonOr(std::string error, const std::string_view fallback)
{
    return error.empty() ? std::string(fallback) : std::move(error);
}
} // namespace

GameplayAudioRouter::GameplayAudioRouter(
    AudioPlaybackManager& playback) noexcept
    : playback_(playback)
{
}

GameplayAudioRouter::~GameplayAudioRouter()
{
    Shutdown();
}

std::optional<std::string> GameplayAudioRouter::Initialize(AudioSystem& audioSystem)
{
    Shutdown();
    audioSystem_ = Borrowed<AudioSystem>(audioSystem);

    for (const std::string_view name : BusNames)
    {
        auto made = audioSystem.CreateBus(name, nullptr);
        if (auto *const reason = std::get_if<std::string>(&made))
        {
            std::string failure = ReasonOr(std::move(*reason), "The audio bus could not be created.");
            Shutdown();
            return failure;
        }
        auto bus = std::get<std::unique_ptr<AudioBus>>(std::move(made));
        ApplyBusVolume(name, *bus);
        buses_.emplace(std::string(name), std::move(bus));
    }

    lastError_.clear();
    musicError_.clear();
    counts_ = {};
    return std::nullopt;
}

void GameplayAudioRouter::Shutdown() noexcept
{
    StopAllVoices();
    effects_.clear();
    bypassedEffects_.clear();
    appliedValues_.clear();
    if (audioSystem_)
        for (auto entry = clips_.begin(); entry != clips_.end(); ++entry)
        {
            auto& sound = entry->second;
            if (!sound.clip) continue;
            const auto* clip = sound.clip.get();
            const bool hasLaterAlias = std::any_of(std::next(entry), clips_.end(),
                [clip](const auto& candidate) { return candidate.second.clip.get() == clip; });
            // Retire the last router alias even while a voice still owns the clip.
            if (hasLaterAlias)
            {
                sound.clip.reset();
                continue;
            }
            // A clip still decoding (the whole song as PCM, its time-stretch with Accelerate) stops now instead of
            // finishing work nobody uses (risk report item 8); one a voice still plays is kept for that voice.
            audioSystem_->DiscardClip(std::move(sound.clip));
        }
    clips_.clear();
    loadedFiles_ = {};
    buses_.clear();
    audioSystem_.Reset();
    lastError_.clear();
    musicError_.clear();
}

std::optional<std::string> GameplayAudioRouter::RegisterSound(SoundId soundId, const std::filesystem::path& path,
                                                              const AudioLoadMode loadMode,
                                                              const bool restartWhilePlaying)
{
    if (audioSystem_ == nullptr)
        return "The gameplay audio router is not initialized.";
    if (soundId.empty())
        return "A gameplay sound ID cannot be empty.";

    auto loaded = audioSystem_->LoadSound(path, loadMode);
    if (auto *const reason = std::get_if<std::string>(&loaded))
        return ReasonOr(std::move(*reason), "The sound could not be loaded.");
    clips_.insert_or_assign(std::move(soundId),
                            RegisteredSound{std::get<std::unique_ptr<AudioClip>>(std::move(loaded)),
                                            restartWhilePlaying && (loadMode == AudioLoadMode::Sample ||
                                                                    loadMode == AudioLoadMode::SampleAsync)});
    return std::nullopt;
}

std::optional<std::string> GameplayAudioRouter::RegisterSoundAliases(const std::span<const SoundId> soundIds,
                                                                     const std::filesystem::path &path,
                                                                     const AudioLoadMode loadMode)
{
    if (audioSystem_ == nullptr)
        return "The gameplay audio router is not initialized.";
    if (soundIds.empty() ||
        std::ranges::any_of(
            soundIds,
            [](const SoundId& soundId)
            {
                return soundId.empty();
            }))
        return "Gameplay sound aliases require non-empty IDs.";

    auto loaded = audioSystem_->LoadSound(path, loadMode);
    if (auto *const reason = std::get_if<std::string>(&loaded))
        return ReasonOr(std::move(*reason), "The sound could not be loaded.");
    const std::shared_ptr<AudioClip> clip = std::get<std::unique_ptr<AudioClip>>(std::move(loaded));
    for (const SoundId& soundId : soundIds)
    {
        clips_.insert_or_assign(
            soundId,
            RegisteredSound{clip, loadMode == AudioLoadMode::Sample ||
                loadMode == AudioLoadMode::SampleAsync});
    }
    return std::nullopt;
}

std::optional<std::string> GameplayAudioRouter::ConfigurePlayback(const PlayOptions &options)
{
    options.Validate();
    musicPitch_ = static_cast<float>(options.preserveMusicPitch ? 1.0 : options.accelerate);
    hitSoundPitch_ = static_cast<float>(options.preserveHitSoundPitch ? 1.0 : options.accelerate);
    const auto music = clips_.find("Music.Track");
    if (music == clips_.end() || !options.preserveMusicPitch || options.accelerate == 1.0)
        return std::nullopt;
    if (auto failed = music->second.clip->PrepareTimeStretch(options.accelerate))
        return ReasonOr(std::move(*failed), "The music's time-stretch could not be prepared.");
    return std::nullopt;
}

AudioResourceState GameplayAudioRouter::PrepareResources()
{
    auto ready = AudioResourceState::Ready;
    loadedFiles_ = {};
    for (auto sound = clips_.begin(); sound != clips_.end(); ++sound)
    {
        const auto &[id, registered] = *sound;
        // Sound ids that share one file share its clip; the loading bar counts the file once.
        const auto sameClip = [&](const auto &entry) { return entry.second.clip == registered.clip; };
        if (std::any_of(clips_.begin(), sound, sameClip))
            continue;
        const auto status = registered.clip->Poll();
        const auto *const reason = std::get_if<std::string>(&status);
        // The music's failure is decided from this same poll: kept for MusicError, not a failure of the resources.
        if (reason && id == "Music.Track")
        {
            musicError_ = *reason;
            continue;
        }
        ++loadedFiles_.total;
        if (reason)
        {
            lastError_ = id + ": " + *reason;
            return AudioResourceState::Failed;
        }
        if (std::get<AudioClipLoadState>(status) == AudioClipLoadState::Loading)
            ready = AudioResourceState::Loading;
        else
            ++loadedFiles_.ready;
    }
    return ready;
}

void GameplayAudioRouter::DropMusic()
{
    if (musicVoice_)
    {
        static_cast<void>(playback_->Stop(*musicVoice_));
        std::erase(voices_, *musicVoice_);
        musicVoice_.reset();
    }
    musicPositioned_ = false;
    musicPastEnd_ = false;
    musicError_.clear();
    const auto music = clips_.find("Music.Track");
    if (music == clips_.end())
        return;
    // The music file is its own clip (no other sound id aliases it); a clip still decoding stops, as in Shutdown.
    if (audioSystem_ != nullptr)
        audioSystem_->DiscardClip(std::move(music->second.clip));
    clips_.erase(music);
}

std::optional<ContinuingMusic> GameplayAudioRouter::ReleaseMusic(std::filesystem::path audioPath,
                                                                 const std::uint64_t sourcePosition, const double rate)
{
    const auto music = clips_.find("Music.Track");
    const auto bus = buses_.find("Music");
    const bool parts = music != clips_.end() && bus != buses_.end();
    // Moved past the music's end, the voice stands paused where it was left: there is no music to go on.
    const bool playing = !musicPastEnd_ && FindMusicVoice() != nullptr;
    if (!parts || audioSystem_ == nullptr || !playing)
        return std::nullopt;
    // The effects go with the bus, each with the value it had; a bypassed one is already the original sound.
    std::map<AudioEffectType, ReleasedMusicBus::Effect> effects;
    const auto found = effects_.find("Music");
    if (found != effects_.end())
        for (auto &[type, effect] : found->second)
        {
            const bool bypassed = bypassedEffects_.contains(std::pair{std::string_view{"Music"}, type});
            // The Music bus's value for the command that drives this effect.
            const auto applied = std::ranges::find_if(appliedValues_, [type](const auto &entry) {
                return entry.first.second == "Music" && EffectTypeOf(entry.first.first) == type;
            });
            const bool active = !bypassed && applied != appliedValues_.end();
            const auto from =
                active ? std::optional(audio_effects::ParameterValue(type, applied->second)) : std::nullopt;
            effects.emplace(type, ReleasedMusicBus::Effect{std::move(effect), from});
        }
    const auto volume = appliedValues_.find(std::pair{EffectCommandType::BusVolume, std::string_view{"Music"}});
    // A restart-key fade eases back with the automation, so the result screen does not jump to full volume.
    const double automation = (volume == appliedValues_.end() ? 1.0 : volume->second) * musicFade_;
    ReleasedMusicBus releasedBus(bus->second, std::move(effects), automation);
    releasedBus.SetPlayerVolume(musicVolume_);
    // The new owner holds the voice before the router lets go of it, so a failure up to here leaves the voice with the
    // router, which stops it.
    std::optional<ContinuingMusic> released;
    released.emplace(*playback_, *audioSystem_,
                     ContinuingMusic::Parts{music->second.clip, *musicVoice_, std::move(releasedBus),
                                            std::move(audioPath), sourcePosition, rate});
    std::erase(voices_, *musicVoice_);
    musicVoice_.reset();
    musicPositioned_ = false;
    musicPastEnd_ = false;
    clips_.erase(music);
    if (found != effects_.end())
    {
        std::erase_if(bypassedEffects_, [](const auto &entry) { return entry.first == "Music"; });
        effects_.erase(found);
    }
    // Later volume and automation calls of this session no longer reach the released bus.
    buses_.erase(bus);
    return released;
}

void GameplayAudioRouter::PlayNow(
    const std::span<const AudioCueRequest> cues)
{
    Route(cues, nullptr);
}
AudioResourceState GameplayAudioRouter::PrepareMusicAt(RhythmTime position)
{
    using Preparation = AudioResourceState;
    const auto found = clips_.find("Music.Track");
    if (found == clips_.end())
    {
        musicError_ = "No music clip is registered.";
        return Preparation::Failed;
    }
    auto status = found->second.clip->Poll();
    if (auto *const reason = std::get_if<std::string>(&status))
    {
        musicError_ = std::move(*reason);
        return Preparation::Failed;
    }
    if (std::get<AudioClipLoadState>(status) == AudioClipLoadState::Loading)
        return Preparation::Loading;
    auto duration = found->second.clip->GetDurationMicroseconds();
    if (auto *const reason = std::get_if<std::string>(&duration))
    {
        musicError_ = std::move(*reason);
        return Preparation::Failed;
    }
    const auto sourcePosition = static_cast<std::uint64_t>(std::max(position.count(), RhythmTime::rep{}));
    musicPastEnd_ = sourcePosition >= std::get<std::uint64_t>(duration);
    if (musicPastEnd_)
        return Preparation::Ready;
    DropEndedMusicVoice();
    if (musicVoice_)
        return PositionMusicVoice(sourcePosition);
    return StartMusicVoice(found->second.clip, sourcePosition);
}

void GameplayAudioRouter::DropEndedMusicVoice()
{
    const auto* voice = FindMusicVoice();
    if (!voice || voice->IsPlaying())
        return;
    static_cast<void>(playback_->Stop(*musicVoice_));
    std::erase(voices_, *musicVoice_);
    musicVoice_.reset();
}

AudioResourceState GameplayAudioRouter::PositionMusicVoice(const std::uint64_t sourcePosition)
{
    using Preparation = AudioResourceState;
    if (!musicPositioned_)
    {
        if (auto failed = playback_->Restart(*musicVoice_, PausedMusicSettings(sourcePosition), MusicBus()))
        {
            musicError_ = std::move(*failed);
            return Preparation::Failed;
        }
        musicPositioned_ = true;
    }
    auto* const voice = FindMusicVoice();
    if (!voice)
    {
        musicError_ = "The prepared music voice is no longer available.";
        return Preparation::Failed;
    }
    auto prepared = voice->PreparationState();
    if (auto *const reason = std::get_if<std::string>(&prepared))
    {
        musicError_ = std::move(*reason);
        return Preparation::Failed;
    }
    const bool ready = std::get<AudioPreparationState>(prepared) == AudioPreparationState::Ready;
    return ready ? Preparation::Ready : Preparation::Loading;
}

AudioResourceState GameplayAudioRouter::StartMusicVoice(const std::shared_ptr<AudioClip>& clip,
                                                           const std::uint64_t sourcePosition)
{
    auto played = playback_->Play(clip, PausedMusicSettings(sourcePosition), MusicBus());
    if (auto *const reason = std::get_if<std::string>(&played))
    {
        musicVoice_.reset();
        musicError_ = std::move(*reason);
        return AudioResourceState::Failed;
    }
    musicVoice_ = std::get<AudioPlaybackId>(played);
    voices_.push_back(*musicVoice_);
    musicPositioned_ = true;
    return AudioResourceState::Loading;
}

AudioPlaybackSettings GameplayAudioRouter::PausedMusicSettings(const std::uint64_t sourcePosition) const noexcept
{
    AudioPlaybackSettings settings;
    settings.startPaused = true;
    settings.pitch = musicPitch_ * musicSpeed_;
    settings.startPositionMicroseconds = sourcePosition;
    return settings;
}

std::shared_ptr<AudioBus> GameplayAudioRouter::MusicBus() const
{
    const auto bus = buses_.find("Music");
    return bus == buses_.end() ? nullptr : bus->second;
}

bool GameplayAudioRouter::StartPreparedMusic(RhythmTime sourceStart, const RhythmTimer &timer)
{
    if (musicPastEnd_ || !musicVoice_)
        return true; // No source audio remains beyond the song's end.
    auto *voice = FindMusicVoice();
    if (!voice)
    {
        musicError_ = "The prepared music voice is no longer available.";
        return false;
    }
    auto failed = voice->SetDelay(timer.ToDspClock(sourceStart), std::nullopt);
    if (!failed)
        failed = voice->SetPaused(false);
    if (failed)
    {
        musicError_ = std::move(*failed);
        return false;
    }
    musicError_.clear();
    return true;
}
void GameplayAudioRouter::ResetAutomation()
{
    appliedValues_.clear();
    for (const auto name : {"HitSound", "TickSound", "UserInputFeedback"})
        if (auto *bus = FindBus(name))
            ApplyBusVolume(name, *bus);
    for (auto &[bus, effects] : effects_)
        for (auto &[type, effect] : effects)
        {
            if (auto failed = effect->SetBypass(true))
                lastError_ = std::move(*failed);
            else
                bypassedEffects_.emplace(bus, type);
        }
}

void GameplayAudioRouter::SetVolumes(const float music, const float effects)
{
    musicVolume_ = std::max(music, 0.0F);
    effectsVolume_ = std::max(effects, 0.0F);
    for (const auto &[name, bus] : buses_)
        ApplyBusVolume(name, *bus);
}

void GameplayAudioRouter::SetMusicFade(const float fade)
{
    const float clamped = std::clamp(fade, 0.0F, 1.0F);
    if (clamped == musicFade_)
        return;
    musicFade_ = clamped;
    if (const auto found = buses_.find("Music"); found != buses_.end())
        ApplyBusVolume(found->first, *found->second);
}

float GameplayAudioRouter::BusGain(const std::string_view busId) const noexcept
{
    return busId == "Music" ? musicVolume_ * musicFade_ : effectsVolume_;
}

void GameplayAudioRouter::ApplyBusVolume(const std::string_view busId, AudioBus &bus)
{
    const auto applied = appliedValues_.find(std::pair{EffectCommandType::BusVolume, busId});
    const double automation = applied == appliedValues_.end() ? 1.0 : std::max(applied->second, 0.0);
    if (auto failed = bus.SetVolume(static_cast<float>(automation) * BusGain(busId)))
        lastError_ = std::move(*failed);
}

void GameplayAudioRouter::Schedule(
    const std::span<const AudioCueRequest> cues,
    const RhythmTimer& timer)
{
    Route(cues, &timer);
}

void GameplayAudioRouter::Route(
    const std::span<const AudioCueRequest> cues,
    const RhythmTimer* const timer)
{
    if (audioSystem_ == nullptr)
    {
        return;
    }
    // Raw, not a clock snapshot: a cue the mixer has not reached keeps its
    // deadline, and the snapshot estimate can lead what was actually mixed.
    const std::uint64_t currentDspClock =
        timer != nullptr ? audioSystem_->DspClock() : 0;
    for (const AudioCueRequest& cue : cues)
    {
        ++counts_.requested;
        const auto sound = clips_.find(cue.sound.View());
        if (sound == clips_.end())
        {
            ++counts_.unregistered;
            lastError_ = "No AudioClip is registered for SoundId: " +
                std::string(cue.sound.View());
            continue;
        }

        AudioPlaybackSettings settings;
        settings.volume = std::max(cue.volume, 0.0F);
        settings.pitch = std::max(cue.pitch * (cue.sound.View().starts_with("Gameplay.Metronome.") ? 1.0F : hitSoundPitch_), 0.01F);
        if (timer != nullptr)
        {
            const std::uint64_t requestedClock =
                timer->ToDspClock(cue.timelineTime);
            // A clock already mixed starts the sample at once.
            if (requestedClock > currentDspClock)
                settings.startDspClock = requestedClock;
        }
        const auto bus = buses_.find(cue.bus.View());
        const std::shared_ptr<AudioBus> playbackBus =
            bus == buses_.end() ? nullptr : bus->second;
        const std::string_view busName =
            playbackBus != nullptr ? BusNameEntry(bus->first) : std::string_view{};

        const AudioClip* const clipAddress =
            sound->second.clip.get();
        if (sound->second.restartWhilePlaying)
        {
            const auto active = sampleVoices_.find(clipAddress);
            if (active != sampleVoices_.end())
            {
                AudioVoice* const voice =
                    playback_->FindVoice(active->second);
                if (voice != nullptr && voice->IsPlaying())
                {
                    RestartSample(active->second, settings, playbackBus, busName, timer == nullptr);
                    continue;
                }

                const AudioPlaybackId finishedId =
                    active->second;
                sampleVoices_.erase(active);
                std::erase(voices_, finishedId);
                if (voice != nullptr)
                {
                    static_cast<void>(playback_->Stop(finishedId));
                }
            }
        }

        auto started = playback_->Play(sound->second.clip, settings, playbackBus);
        if (auto *const reason = std::get_if<std::string>(&started))
        {
            ++counts_.failed;
            lastError_ = std::move(*reason);
            continue;
        }
        ++counts_.newVoices;
        const AudioPlaybackId voice = std::get<AudioPlaybackId>(started);
        voices_.push_back(voice);
        if (sound->second.restartWhilePlaying)
        {
            sampleVoices_.insert_or_assign(clipAddress, voice);
            // A new voice plays from the start at the next mix, like a restart would.
            if (timer == nullptr)
                restartGate_.Remember(RestartRequest(voice, busName, settings));
            else
                restartGate_.Forget(voice);
        }
    }
}

SampleRestartGate::Request GameplayAudioRouter::RestartRequest(const AudioPlaybackId voice,
                                                               const std::string_view busName,
                                                               const AudioPlaybackSettings &settings) const noexcept
{
    // The engine reports 0 while it cannot read the mixer clock.
    const std::uint64_t dspClock = audioSystem_->DspClock();
    return {voice, busName, settings.volume, settings.pitch,
            dspClock != 0 ? std::optional{dspClock} : std::nullopt};
}

void GameplayAudioRouter::RestartSample(const AudioPlaybackId id, const AudioPlaybackSettings &settings,
                                        const std::shared_ptr<AudioBus> &bus, const std::string_view busName,
                                        const bool immediate)
{
    // Immediate restarts the mixer has not read yet are dropped by the gate; a scheduled
    // restart moves the voice to a later clock, so the gate forgets it.
    if (!immediate)
        restartGate_.Forget(id);
    else if (!restartGate_.Admit(RestartRequest(id, busName, settings)))
    {
        ++counts_.sameMixSkips;
        return;
    }
    auto failed = playback_->Restart(id, settings, bus);
    if (!failed)
    {
        ++counts_.restarts;
        return;
    }
    ++counts_.failed;
    lastError_ = std::move(*failed);
    restartGate_.Forget(id);
}

void GameplayAudioRouter::ApplyAutomation(
    const std::span<const AutomationValue> values)
{
    for (const AutomationValue& value : values)
    {
        ApplyAutomationValue(value);
    }
}

void GameplayAudioRouter::PauseMusicAndStopSamples()
{
    for (const auto id : voices_)
    {
        auto* voice = playback_->FindVoice(id);
        if (!voice)
            continue;
        if (id == musicVoice_ && voice->IsPlaying())
        {
            if (auto failed = voice->SetPaused(true))
            {
                if (voice->IsPlaying())
                    lastError_ = std::move(*failed);
                static_cast<void>(playback_->Stop(id));
                musicVoice_.reset();
            }
        }
        else
            static_cast<void>(playback_->Stop(id));
    }
    std::erase_if(voices_, [this](auto id) { return id != musicVoice_ || !playback_->FindVoice(id); });
    if (!FindMusicVoice())
        musicVoice_.reset();
    musicPositioned_ = false;
    sampleVoices_.clear();
    restartGate_.Clear();
    appliedValues_.clear();
}

void GameplayAudioRouter::StopAllVoices() noexcept
{
    // Stop only this session; menu/UI playback may share the manager.
    for (const AudioPlaybackId id : voices_)
    {
        if (playback_->FindVoice(id) != nullptr)
            StopPlayback(*playback_, id);
    }
    voices_.clear();
    musicVoice_.reset();
    musicPositioned_ = false;
    musicPastEnd_ = false;
    sampleVoices_.clear();
    restartGate_.Clear();
    appliedValues_.clear();
}

void GameplayAudioRouter::Update()
{
    std::erase_if(
        voices_,
        [this](const AudioPlaybackId id)
        {
            const AudioVoice* voice = playback_->FindVoice(id);
            // The common playback manager polls native channels once.
            return voice == nullptr;
        });
    std::erase_if(sampleVoices_,
                  [this](const auto &entry) { return playback_->FindVoice(entry.second) == nullptr; });
}

std::string_view GameplayAudioRouter::LastError() const noexcept
{
    return lastError_;
}

AudioBus* GameplayAudioRouter::FindBus(
    const std::string_view id) noexcept
{
    const auto bus = buses_.find(id);
    return bus != buses_.end() ? bus->second.get() : nullptr;
}

AudioVoice* GameplayAudioRouter::FindMusicVoice() noexcept
{
    return musicVoice_ ? playback_->FindVoice(*musicVoice_) : nullptr;
}

AudioEffect* GameplayAudioRouter::EnsureEffect(
    const std::string_view busId,
    const AudioEffectType type)
{
    AudioBus* const bus = FindBus(busId);
    if (bus == nullptr)
    {
        lastError_ = "Automation references an unknown audio bus: " +
            std::string(busId);
        return nullptr;
    }

    // A bus seen before is found by its view; only its first effect copies the name.
    auto busEntry = effects_.find(busId);
    if (busEntry == effects_.end())
        busEntry = effects_.try_emplace(std::string(busId)).first;
    auto& busEffects = busEntry->second;
    const auto existing = busEffects.find(type);
    if (existing != busEffects.end())
    {
        return existing->second.get();
    }
    auto added = bus->AddEffect(type);
    if (auto *const reason = std::get_if<std::string>(&added))
    {
        lastError_ = std::move(*reason);
        return nullptr;
    }
    auto effect = std::get<std::unique_ptr<AudioEffect>>(std::move(added));
    AudioEffect* const result = effect.get();
    busEffects.emplace(type, std::move(effect));
    return result;
}

void GameplayAudioRouter::ApplyAutomationValue(
    const AutomationValue& value)
{
    const std::string_view target = value.target.empty()
        ? std::string_view{"HitSound"}
        : std::string_view{value.target};
    // Nothing below erases from appliedValues_, so `applied` stays valid until rememberApplied.
    const auto applied = appliedValues_.find(std::pair{value.type, target});
    if (applied != appliedValues_.end() && applied->second == value.value)
        return;
    // Only a key seen for the first time copies the bus name.
    const auto rememberApplied = [&]
    {
        if (applied != appliedValues_.end())
            applied->second = value.value;
        else
            appliedValues_.emplace_hint(applied, std::pair{value.type, std::string(target)}, value.value);
    };
    if (value.type == EffectCommandType::BusVolume)
    {
        if (AudioBus *const bus = FindBus(target); bus != nullptr)
        {
            const float automation = static_cast<float>(std::max(value.value, 0.0));
            if (auto failed = bus->SetVolume(automation * BusGain(target)))
                lastError_ = std::move(*failed);
            else
                rememberApplied();
        }
        return;
    }

    const std::optional<AudioEffectType> effectType = EffectTypeOf(value.type);
    if (!effectType)
        return;
    const AudioEffectParameter parameter = audio_effects::ParameterOf(*effectType);
    const float parameterValue = audio_effects::ParameterValue(*effectType, value.value);

    auto *effect = EnsureEffect(target, *effectType);
    if (!effect)
        return;
    const auto pending = bypassedEffects_.find(std::pair{target, *effectType});
    if (pending != bypassedEffects_.end())
    {
        if (auto failed = effect->SetBypass(false))
        {
            lastError_ = std::move(*failed);
            return;
        }
        bypassedEffects_.erase(pending);
    }
    if (auto failed = effect->SetParameter(parameter, parameterValue))
        lastError_ = std::move(*failed);
    else
        rememberApplied();
}

void GameplayAudioRouter::PrepareAutomation(std::span<const CompiledEffectCommand> commands)
{
    for (const auto &compiled : commands)
    {
        const std::optional<AudioEffectType> effectType = EffectTypeOf(compiled.command.Type());
        if (!effectType)
            continue;
        const AudioEffectType type = *effectType;
        const std::string_view named = EffectTarget(compiled.command);
        const std::string target{named.empty() ? std::string_view{"HitSound"} : named};
        if (const auto bus = effects_.find(target); bus != effects_.end() && bus->second.contains(type))
            continue;
        if (auto *effect = EnsureEffect(target, type))
        {
            if (auto failed = effect->SetBypass(true))
                lastError_ = std::move(*failed);
            else
                bypassedEffects_.emplace(target, type);
        }
    }
}

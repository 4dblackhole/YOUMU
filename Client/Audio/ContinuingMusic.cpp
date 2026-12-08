#include "Audio/ContinuingMusic.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

using namespace PhantomCore;

namespace
{
    constexpr double MicrosecondsPerSecond = 1'000'000.0;

    // A filter cutoff moves by equal ratios (equal steps to the ear); the reverb level moves in dB.
    [[nodiscard]] float EasedParameter(const AudioEffectType type, const float from, const double progress)
    {
        if (type == AudioEffectType::Reverb)
            return static_cast<float>(from + (ReleasedMusicBus::SilentReverbDb - from) * progress);
        const float to =
            type == AudioEffectType::LowPass ? ReleasedMusicBus::OpenLowPassHz : ReleasedMusicBus::OpenHighPassHz;
        const double start = std::max(static_cast<double>(from), 1.0);
        return static_cast<float>(start * std::pow(to / start, progress));
    }

    [[nodiscard]] AudioEffectParameter ParameterOf(const AudioEffectType type) noexcept
    {
        return type == AudioEffectType::Reverb ? AudioEffectParameter::WetLevelDb : AudioEffectParameter::CutoffHz;
    }
} // namespace

ReleasedMusicBus::ReleasedMusicBus(std::shared_ptr<AudioBus> bus, std::map<AudioEffectType, Effect> effects,
                                   const double automationVolume)
    : bus_(std::move(bus)), effects_(std::move(effects)), automationFrom_(std::max(automationVolume, 0.0))
{
}

double ReleasedMusicBus::AutomationVolume() const noexcept
{
    return automationFrom_ + (1.0 - automationFrom_) * std::min(progress_, 1.0);
}

void ReleasedMusicBus::Update(const double deltaSeconds)
{
    if (Eased())
        return;
    progress_ = std::min(progress_ + std::max(deltaSeconds, 0.0) / EaseSeconds, 1.0);
    Apply();
}

void ReleasedMusicBus::SetPlayerVolume(const float volume)
{
    playerVolume_ = std::max(volume, 0.0F);
    std::string ignored;
    if (bus_)
        static_cast<void>(bus_->SetVolume(static_cast<float>(AutomationVolume()) * playerVolume_, ignored));
}

void ReleasedMusicBus::Apply()
{
    std::string ignored;
    for (auto &[type, entry] : effects_)
    {
        if (!entry.active || !entry.effect)
            continue;
        if (Eased())
        {
            // At the end of its ease the effect leaves the sound unchanged; bypassing it takes it out entirely.
            static_cast<void>(entry.effect->SetBypass(true, ignored));
            entry.active = false;
            continue;
        }
        const float value = EasedParameter(type, entry.from, progress_);
        static_cast<void>(entry.effect->SetParameter(ParameterOf(type), value, ignored));
    }
    SetPlayerVolume(playerVolume_);
}

ContinuingMusic::ContinuingMusic(AudioPlaybackManager &playback, AudioSystem &audio, Parts parts)
    : playback_(&playback), audio_(&audio), parts_(std::move(parts))
{
}

ContinuingMusic::ContinuingMusic(ContinuingMusic &&other) noexcept
    : playback_(other.playback_), audio_(other.audio_), parts_(std::move(other.parts_))
{
    other.parts_.reset();
}

ContinuingMusic &ContinuingMusic::operator=(ContinuingMusic &&other) noexcept
{
    if (this == &other)
        return *this;
    Stop();
    playback_ = other.playback_;
    audio_ = other.audio_;
    parts_ = std::move(other.parts_);
    other.parts_.reset();
    return *this;
}

ContinuingMusic::~ContinuingMusic()
{
    Stop();
}

void ContinuingMusic::Stop() noexcept
{
    if (!parts_)
        return;
    try
    {
        std::string ignored;
        static_cast<void>(playback_->Stop(parts_->voice, ignored));
    }
    catch (...) // style-allow(catch): a stop that throws must not leave a destructor; the voice then plays out.
    {
        // The manager keeps a voice it could not stop until it plays out or the audio system shuts down.
    }
    // A clip a voice still plays stays with that voice; the audio system keeps it until its native work settles.
    if (parts_->clip)
        audio_->DiscardClip(std::move(parts_->clip));
    parts_.reset();
}

bool ContinuingMusic::Update(const double deltaSeconds, const float musicVolume)
{
    if (!parts_)
        return false;
    parts_->bus.Update(deltaSeconds);
    parts_->bus.SetPlayerVolume(musicVolume);
    const double elapsed = std::max(deltaSeconds, 0.0) * parts_->rate * MicrosecondsPerSecond;
    parts_->positionMicroseconds += static_cast<std::uint64_t>(std::llround(elapsed));
    return Playing();
}

std::filesystem::path ContinuingMusic::AudioPath() const
{
    return parts_ ? parts_->audioPath : std::filesystem::path{};
}

std::uint64_t ContinuingMusic::PositionMicroseconds() const noexcept
{
    return parts_ ? parts_->positionMicroseconds : 0;
}

bool ContinuingMusic::Playing() const noexcept
{
    return parts_ && playback_->FindVoice(parts_->voice) != nullptr;
}

std::optional<ContinuingMusic::Parts> ContinuingMusic::TakeParts() noexcept
{
    std::optional<Parts> parts = std::move(parts_);
    parts_.reset();
    return parts;
}

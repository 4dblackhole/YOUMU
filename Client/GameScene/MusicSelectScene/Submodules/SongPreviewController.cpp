#include "SongPreviewController.h"
#include "App/MusicLoadMode.h"
#include "GameLog/GameLog.h"
#include "SongSelectLayout.h"
#include <algorithm>
using namespace PhantomCore;

namespace
{
}

void SongPreviewController::SyncTrack(const std::optional<std::filesystem::path> &audioPath, const bool resume,
                                      const std::uint64_t startMicroseconds)
{
    if (audioSystem_ == nullptr)
        return;
    SetStartPosition(startMicroseconds);
    if (audioPath != trackPath_)
    {
        BeginTrack(audioPath);
        return;
    }
    // Song select keeps its song audible, but never retries a file that already failed every frame.
    // Nor one waiting out the pause before its repeat.
    const bool idle = !transport_.IsPlaying() && !trackFailed_ && !repeatWait_;
    if (resume && idle)
        Play();
}

void SongPreviewController::SetStartPosition(const std::uint64_t startMicroseconds) noexcept
{
    if (startMicroseconds == startMicroseconds_)
        return;
    startMicroseconds_ = startMicroseconds;
    startPastEndReported_ = false;
}

void SongPreviewController::BeginTrack(const std::optional<std::filesystem::path> &audioPath)
{
    FadeOutCurrent();
    trackPath_ = audioPath;
    trackFailed_ = false;
    startPastEndReported_ = false;
    repeatWait_.reset();
    transportRate_ = 1.0;
    if (!trackPath_)
    {
        if (pendingPreviewSlot_)
            StopPreviewSlot(previewSlots_[*pendingPreviewSlot_]);
        pendingPreviewSlot_.reset();
        transport_ = {};
        return;
    }
    // Its length is unknown until it opens; PollPendingTrack moves a start a voice cannot reach back to the beginning.
    transport_.BeginTrack();
    transport_.Seek(startMicroseconds_);
    LoadTrack();
}

void SongPreviewController::BeginTransport()
{
    // Taken while the length of the song that played is still known.
    const std::uint64_t start = ResolveStartPosition();
    transport_.BeginTrack();
    transport_.Seek(start);
    transportRate_ = 1.0;
}

void SongPreviewController::Adopt(ContinuingMusic music)
{
    if (audioSystem_ == nullptr)
        return;
    std::optional<ContinuingMusic::Parts> parts = music.TakeParts();
    if (!parts)
        return;
    FadeOutCurrent();
    if (pendingPreviewSlot_)
    {
        StopPreviewSlot(previewSlots_[*pendingPreviewSlot_]);
        pendingPreviewSlot_.reset();
    }
    const std::size_t slotIndex = !previewSlots_[0].playbackId && !previewSlots_[0].clip ? 0U : 1U;
    PreviewSlot &slot = previewSlots_[slotIndex];
    StopPreviewSlot(slot);
    trackPath_ = parts->audioPath;
    trackFailed_ = false;
    startPastEndReported_ = false;
    repeatWait_.reset();
    if (audioPlayback_->FindVoice(parts->voice) == nullptr)
    {
        // It ended just now, before the manager let it go: the song starts at its start position at once.
        audioSystem_->DiscardClip(std::move(parts->clip));
        transport_.BeginTrack();
        transport_.Seek(startMicroseconds_);
        LoadTrack();
        return;
    }
    slot.clip = std::move(parts->clip);
    slot.playbackId = parts->voice;
    slot.audioPath = *trackPath_;
    slot.volume = 1.0F;
    slot.targetVolume = 1.0F;
    // The bus kept automation times the player's volume; now the voice takes the player's volume and the bus only the
    // easing automation, so the song stays as loud.
    slot.carriedBus.emplace(std::move(parts->bus));
    slot.carriedBus->SetPlayerVolume(1.0F);
    std::string error;
    if (AudioVoice *const voice = FindVoice(slot))
        static_cast<void>(voice->SetVolume(volumeScale_, error));
    appliedVolumeScale_ = volumeScale_;
    transport_.BeginTrack();
    transport_.SetDuration(slot.clip ? slot.clip->GetDurationMicroseconds(error) : std::nullopt);
    transport_.Seek(parts->positionMicroseconds);
    transportRate_ = parts->rate;
    currentPreviewSlot_ = slotIndex;
}

std::uint64_t SongPreviewController::ResolveStartPosition()
{
    const std::optional<std::uint64_t> last = transport_.LastStartMicroseconds();
    if (!last || startMicroseconds_ <= *last)
        return startMicroseconds_;
    ReportStartPastEnd(startMicroseconds_, transport_.DurationMicroseconds());
    return 0;
}

void SongPreviewController::ReportStartPastEnd(const std::uint64_t rejectedMicroseconds,
                                               const std::optional<std::uint64_t> durationMicroseconds)
{
    if (startPastEndReported_)
        return;
    startPastEndReported_ = true;
    constexpr std::uint64_t PerMillisecond = MusicPlayerState::MicrosecondsPerMillisecond;
    const std::string length =
        durationMicroseconds ? std::to_string(*durationMicroseconds / PerMillisecond) + " ms" : "length unknown";
    game_log::Write("song preview position " + std::to_string(rejectedMicroseconds / PerMillisecond) +
                    " ms cannot start in " + game_log::ToUtf8(trackPath_->wstring()) + " (" + length +
                    "); it plays from the beginning");
}

void SongPreviewController::RestartTrack()
{
    if (!trackPath_ || audioSystem_ == nullptr)
        return;
    trackFailed_ = false;
    repeatWait_.reset();
    if (auto *slot = CurrentSlot())
    {
        // The open voice moves to the start in place, so the known length stays.
        transport_.Stop();
        transport_.Play();
        transport_.Seek(ResolveStartPosition());
        if (RestartVoice(*slot))
            return;
        StopPreviewSlot(*slot);
        currentPreviewSlot_.reset();
    }
    BeginTransport();
    LoadTrack();
}

void SongPreviewController::LoadTrack()
{
    // A file opened afresh plays at normal speed.
    transportRate_ = 1.0;
    if (pendingPreviewSlot_)
    {
        StopPreviewSlot(previewSlots_[*pendingPreviewSlot_]);
        pendingPreviewSlot_.reset();
    }
    // The other slot may still be fading the previous song out; it yields to the new song.
    const std::size_t slotIndex =
        currentPreviewSlot_.has_value()
            ? 1U - *currentPreviewSlot_
            : (!previewSlots_[0].playbackId && !previewSlots_[0].clip ? 0U : 1U);
    PreviewSlot &slot = previewSlots_[slotIndex];
    StopPreviewSlot(slot);

    std::string errorMessage;
    std::unique_ptr<AudioClip> loadedClip =
        audioSystem_->LoadSound(*trackPath_, MusicLoadMode(loading_), errorMessage);
    if (loadedClip == nullptr)
    {
        FailTrack(errorMessage);
        return;
    }
    slot.clip = std::shared_ptr<AudioClip>(std::move(loadedClip));
    slot.audioPath = *trackPath_;
    pendingPreviewSlot_ = slotIndex;
}

void SongPreviewController::FailTrack(const std::string_view reason)
{
    trackFailed_ = true;
    transport_.Stop();
    game_log::Write("song preview not played: " + game_log::ToUtf8(trackPath_->wstring()) + ": " + std::string(reason));
}

void SongPreviewController::PollPendingTrack()
{
    if (!pendingPreviewSlot_)
        return;
    auto &pending = previewSlots_[*pendingPreviewSlot_];
    const auto status = pending.clip->Poll();
    if (status == AudioClipStatus{AudioClipLoadState::Loading})
        return;
    const auto slotIndex = *pendingPreviewSlot_;
    pendingPreviewSlot_.reset();
    const bool current = trackPath_ == pending.audioPath;
    if (current && status == AudioClipStatus{AudioClipLoadState::Ready})
    {
        std::string error;
        const std::optional<std::uint64_t> duration = pending.clip->GetDurationMicroseconds(error);
        const std::uint64_t asked = transport_.PositionMicroseconds();
        if (duration)
            transport_.SetDuration(*duration);
        // A start a voice cannot reach (in the last moment of the song, past it, or in a song of unknown length)
        // plays the song from the beginning.
        const std::optional<std::uint64_t> last = transport_.LastStartMicroseconds();
        if (asked > 0 && (!last || asked > *last))
        {
            ReportStartPastEnd(asked, duration);
            transport_.Seek(0);
        }
        PlayPendingPreview(slotIndex);
        return;
    }
    if (current)
    {
        const auto *const reason = std::get_if<std::string>(&status);
        FailTrack(reason ? *reason : "The audio did not load.");
    }
    StopPreviewSlot(pending);
}

void SongPreviewController::PlayPendingPreview(const std::size_t slotIndex)
{
    auto &slot = previewSlots_[slotIndex];
    // A song paused or seeked while it opened starts where the transport says.
    const bool seeks = transport_.PositionMicroseconds() > 0;
    AudioPlaybackSettings settings;
    settings.volume = 0.0F;
    settings.startPositionMicroseconds = transport_.PositionMicroseconds();
    settings.startPaused = seeks || !transport_.IsPlaying();
    std::string errorMessage;
    const std::optional<AudioPlaybackId> playbackId = audioPlayback_->Play(slot.clip, settings, nullptr, errorMessage);
    if (!playbackId)
    {
        FailTrack(errorMessage);
        StopPreviewSlot(slot);
        return;
    }
    slot.playbackId = playbackId;
    slot.volume = 0.0F;
    slot.targetVolume = 1.0F;
    slot.awaitingPreparation = seeks;
    currentPreviewSlot_ = slotIndex;
}

bool SongPreviewController::RestartVoice(PreviewSlot &slot)
{
    // A carried song's voice keeps the play's pitch only as set when it started (a restart would play it at 1, and a
    // time-stretched clip at the play's tempo); its callers open the file afresh at normal speed instead.
    if (slot.carriedBus)
        return false;
    // Rewinding or seeking reuses the channel. It resumes once the stream has reached the new position.
    AudioPlaybackSettings settings;
    settings.volume = slot.volume * volumeScale_;
    settings.startPositionMicroseconds = transport_.PositionMicroseconds();
    settings.startPaused = true;
    std::string errorMessage;
    if (!slot.playbackId || !audioPlayback_->Restart(*slot.playbackId, settings, nullptr, errorMessage))
        return false;
    slot.awaitingPreparation = true;
    return true;
}

bool SongPreviewController::UpdatePreparation(PreviewSlot &slot)
{
    AudioVoice *const voice = FindVoice(slot);
    if (voice == nullptr)
        return true;
    const auto status = voice->PreparationState();
    const auto *const state = std::get_if<AudioPreparationState>(&status);
    if (state != nullptr && *state == AudioPreparationState::Loading)
        return true;
    slot.awaitingPreparation = false;
    if (state == nullptr)
        return false;
    const bool current = currentPreviewSlot_ && &previewSlots_[*currentPreviewSlot_] == &slot;
    if (current && transport_.IsPlaying())
    {
        std::string error;
        static_cast<void>(voice->SetPaused(false, error));
    }
    return true;
}

void SongPreviewController::SetVolumeScale(const float scale) noexcept
{
    volumeScale_ = std::max(scale, 0.0F);
}

void SongPreviewController::Play()
{
    if (!trackPath_ || audioSystem_ == nullptr)
        return;
    // A stopped song (the title's Stop, or audio released for play) plays again from its start position.
    const bool fromStop = transport_.Transport() == MusicTransport::Stopped;
    repeatWait_.reset();
    transport_.Play();
    if (fromStop)
        transport_.Seek(ResolveStartPosition());
    if (auto *slot = CurrentSlot())
    {
        // A stopped voice was rewound to the beginning (and may still be getting there): it moves to a later start
        // at once, like a seek. Otherwise it unpauses, or once it is ready.
        if (fromStop && transport_.PositionMicroseconds() > 0)
        {
            if (RestartVoice(*slot))
                return;
        }
        else if (slot->awaitingPreparation)
            return;
        else
        {
            std::string error;
            AudioVoice *const voice = FindVoice(*slot);
            if (voice != nullptr && voice->SetPaused(false, error))
                return;
        }
        StopPreviewSlot(*slot);
        currentPreviewSlot_.reset();
    }
    if (pendingPreviewSlot_)
        return;
    // Released or failed audio opens again from the remembered position.
    trackFailed_ = false;
    LoadTrack();
}

void SongPreviewController::Pause()
{
    repeatWait_.reset();
    transport_.Pause();
    if (auto *slot = CurrentSlot())
    {
        std::string error;
        if (AudioVoice *const voice = FindVoice(*slot))
            static_cast<void>(voice->SetPaused(true, error));
    }
}

void SongPreviewController::TogglePlay()
{
    if (transport_.IsPlaying())
        Pause();
    else
        Play();
}

void SongPreviewController::Stop()
{
    if (!trackPath_)
        return;
    repeatWait_.reset();
    transport_.Stop();
    auto *slot = CurrentSlot();
    if (slot == nullptr)
        return;
    std::string error;
    if (AudioVoice *const voice = FindVoice(*slot))
        static_cast<void>(voice->SetPaused(true, error));
    if (RestartVoice(*slot))
        return;
    StopPreviewSlot(*slot);
    currentPreviewSlot_.reset();
}

void SongPreviewController::Seek(const std::uint64_t positionMicroseconds)
{
    if (!trackPath_)
        return;
    repeatWait_.reset();
    transport_.Seek(positionMicroseconds);
    auto *slot = CurrentSlot();
    if (slot == nullptr || RestartVoice(*slot))
        return;
    StopPreviewSlot(*slot);
    currentPreviewSlot_.reset();
    if (transport_.IsPlaying() && !pendingPreviewSlot_)
        LoadTrack();
}

bool SongPreviewController::UpdatePreviewAudio(const double deltaSeconds, const EndBehavior endBehavior)
{
    PollPendingTrack();
    const float fadeStep = static_cast<float>(std::max(deltaSeconds, 0.0) / song_select::PreviewFadeSeconds);
    const bool scaleChanged = volumeScale_ != appliedVolumeScale_;
    appliedVolumeScale_ = volumeScale_;

    bool currentEnded = false;
    for (std::size_t index = 0; index < previewSlots_.size(); ++index)
    {
        PreviewSlot &slot = previewSlots_[index];
        if (!slot.playbackId)
            continue;
        const bool current = currentPreviewSlot_ == index;
        if (slot.awaitingPreparation && !UpdatePreparation(slot))
        {
            // A seek the stream could not reach fails the song like a file that would not open.
            StopPreviewSlot(slot);
            if (current)
            {
                currentPreviewSlot_.reset();
                FailTrack("The stream could not reach the preview position.");
            }
            continue;
        }
        AudioVoice *const voice = FindVoice(slot);
        if (voice == nullptr)
        {
            // The manager drops a voice once its stream has played out.
            StopPreviewSlot(slot);
            if (current)
            {
                currentPreviewSlot_.reset();
                currentEnded = true;
            }
            continue;
        }

        if (slot.carriedBus)
            slot.carriedBus->Update(deltaSeconds);
        const float previousVolume = slot.volume;
        // A voice still reaching its start is paused: its fade-in waits for it, so it does not start loud.
        if (slot.volume < slot.targetVolume && !slot.awaitingPreparation)
            slot.volume = std::min(slot.volume + fadeStep, slot.targetVolume);
        else if (slot.volume > slot.targetVolume)
            slot.volume = std::max(slot.volume - fadeStep, slot.targetVolume);

        std::string errorMessage;
        const bool volumeChanged = scaleChanged || slot.volume != previousVolume;
        const bool volumeFailed = volumeChanged && !voice->SetVolume(slot.volume * volumeScale_, errorMessage);
        const bool fadedOut = slot.targetVolume <= 0.0F && slot.volume <= 0.0F;
        if (volumeFailed || fadedOut)
        {
            StopPreviewSlot(slot);
            if (current)
                currentPreviewSlot_.reset();
        }
    }

    if (repeatWait_)
    {
        // The pause between the end of the song and its repeat. A screen that does not repeat (the title) takes the
        // end as it is.
        if (endBehavior != EndBehavior::Repeat)
        {
            repeatWait_.reset();
            return true;
        }
        *repeatWait_ -= std::max(deltaSeconds, 0.0);
        if (*repeatWait_ > 0.0)
            return false;
        repeatWait_.reset();
        BeginTransport();
        LoadTrack();
        return false;
    }
    if (currentEnded)
    {
        // Only a playing song reaches its end; a paused voice the mixer dropped reopens on Play.
        if (!transport_.IsPlaying())
            return false;
        if (endBehavior == EndBehavior::Repeat)
        {
            // Song select repeats from the start position of the chart chosen now (osu! does the same), after a pause;
            // the song shows as stopped while it waits.
            repeatWait_ = RepeatPauseSeconds;
            transport_.Stop();
            return false;
        }
        transport_.Stop();
        return true;
    }
    const auto *slot = CurrentSlot();
    if (slot != nullptr && !slot->awaitingPreparation)
        transport_.Advance(deltaSeconds * transportRate_);
    return false;
}

void SongPreviewController::FadeOutCurrent() noexcept
{
    if (currentPreviewSlot_.has_value())
    {
        previewSlots_[*currentPreviewSlot_].targetVolume = 0.0F;
        currentPreviewSlot_.reset();
    }
}

SongPreviewController::PreviewSlot *SongPreviewController::CurrentSlot() noexcept
{
    if (!currentPreviewSlot_)
        return nullptr;
    auto &slot = previewSlots_[*currentPreviewSlot_];
    return slot.playbackId ? &slot : nullptr;
}

AudioVoice *SongPreviewController::FindVoice(const PreviewSlot &slot) noexcept
{
    return slot.playbackId ? audioPlayback_->FindVoice(*slot.playbackId) : nullptr;
}

void SongPreviewController::ReleaseAudio() noexcept
{
    ReleaseSlots();
    transport_.Stop();
    trackFailed_ = false;
}

void SongPreviewController::CloseAudioFiles()
{
    ReleaseAudio();
    if (audioSystem_ != nullptr)
        audioSystem_->ReleaseRetiredClips();
}

void SongPreviewController::StopPreviewAudio() noexcept
{
    ReleaseSlots();
    trackPath_.reset();
    transport_ = {};
    trackFailed_ = false;
}

void SongPreviewController::Shutdown() noexcept
{
    StopPreviewAudio();
    // The engine's audio system goes before the game client that owns this; nothing here uses it after Shutdown.
    audioSystem_.Reset();
}

void SongPreviewController::ReleaseSlots() noexcept
{
    repeatWait_.reset();
    transportRate_ = 1.0;
    for (PreviewSlot &slot : previewSlots_)
        StopPreviewSlot(slot);
    currentPreviewSlot_.reset();
    pendingPreviewSlot_.reset();
}

void SongPreviewController::StopPreviewSlot(PreviewSlot &slot) noexcept
{
    if (slot.playbackId)
    {
        try
        {
            std::string ignoredError;
            static_cast<void>(audioPlayback_->Stop(*slot.playbackId, ignoredError));
        }
        catch (...) // style-allow(catch): Stop's error text may fail to allocate; this noexcept cleanup must go on.
        {
        }
    }
    // Nobody will hear this preview: its decode stops now instead of finishing the whole song, so quick song
    // changes do not pile up decodes. The audio system keeps the clip until its native work settles.
    if (slot.clip && audioSystem_ != nullptr)
        audioSystem_->DiscardClip(std::move(slot.clip));
    slot = {};
}



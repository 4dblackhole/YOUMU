#include "GameFlow/Submodules/GameplayAudioSession.h"
#include "App/MusicLoadMode.h"
#include "App/AssetPaths.h"
#include "GameLog/GameLog.h"
#include "Presentation/ModePresentation.h"
#include "Utf8/Utf8.h"

#include <algorithm>
#include <exception>
#include <format>
#include <functional>
#include <map>
#include <vector>

using namespace PhantomCore;

namespace
{
    // Each skin file is decoded once and shared by its sound ids. A missing file
    // does not stop the others; the first failure is returned for the Scene.
    std::optional<std::string> RegisterModeHitSounds(GameplayAudioRouter &router, const SkinSetSelection &skin,
                                                     const ModePresentation &presentation)
    {
        std::optional<std::string> firstError;
        for (const ModeHitSoundFile &sound : presentation.hitSounds)
        {
            const std::vector<SoundId> ids(sound.soundIds.begin(), sound.soundIds.end());
            const auto failed = router.RegisterSoundAliases(
                ids, ModeHitSound(skin, presentation.hitSoundFolder, sound.file), AudioLoadMode::SampleAsync);
            if (failed && !firstError)
                firstError = ids.front() + ": " + *failed;
        }
        return firstError;
    }
} // namespace

void GameplayAudioSession::Register(AudioSystem &audio, const PlaySession &session,
                                    const GameplayLaunchRequest &request)
{
    registered_ = true;
    error_.clear();
    musicWarning_.reset();
    musicPath_ = request.musicPath;
    if (auto failed = router_.Initialize(audio))
    {
        error_ = std::move(*failed);
        return;
    }
    router_.SetVolumeOnVoices(!knownCues_.empty());
    // A volume the player changed during the play outlasts a registration that is made again.
    const AudioVolumes &volumes = volumes_ ? *volumes_ : request.volumes;
    router_.SetVolumes(volumes.Music(), volumes.Effects());

    std::optional<std::string> hitSoundError;
    if (const auto *presentation = FindModePresentation(session.InputLayout().modeId))
        hitSoundError = RegisterModeHitSounds(router_, *skin_, *presentation);
    router_.PrepareAutomation(session.Effects());

    // Decode chart resources once on session entry, never on a key press.
    // Indices resolving to the same file share one sample/channel.
    std::map<std::filesystem::path, std::vector<SoundId>> chartSounds;
    for (const auto &[id, path] : session.HitSoundFiles())
        chartSounds[path].push_back(id);
    for (const auto &[path, ids] : chartSounds)
    {
        const auto failed = router_.RegisterSoundAliases(ids, path, AudioLoadMode::SampleAsync);
        if (failed && !hitSoundError)
            hitSoundError = ids.front() + ": " + *failed;
    }

    if (session.Options().metronome)
    {
        for (const bool accent : {false, true})
        {
            auto failed = router_.RegisterSound(accent ? "Gameplay.Metronome.Accent" : "Gameplay.Metronome.Beat",
                                                EditorSound(*skin_, accent ? L"MetronomeAccent.wav"
                                                                           : L"MetronomeBeat.wav"),
                                                AudioLoadMode::SampleAsync, false);
            if (failed && !hitSoundError)
                hitSoundError = std::move(failed);
        }
    }
    // Read with the other sounds, before the play starts: nothing is read at the moment the play fails.
    if (auto failed = router_.RegisterSound("Gameplay.Fail", PlayScreenSound(*skin_, L"Fail.wav"), AudioLoadMode::SampleAsync,
                                            false))
        if (!hitSoundError)
            hitSoundError = std::move(failed);
    if (request.musicPath)
    {
        auto musicError =
            router_.RegisterSound("Music.Track", *request.musicPath, MusicLoadMode(request.musicLoading));
        musicRegistered_ = !musicError;
        if (musicError)
            PlayWithoutMusic(std::move(*musicError));
    }
    // Also sets the hit sounds' pitch; it fails only when the music's time-stretch cannot be prepared.
    if (auto musicError = router_.ConfigurePlayback(session.Options()))
        PlayWithoutMusic(std::move(*musicError));
    error_ = hitSoundError.value_or(std::string{});
}

std::optional<ContinuingMusic> GameplayAudioSession::ReleaseMusic(const RhythmTime time, const double rate)
{
    if (!musicRegistered_ || !musicPath_)
        return std::nullopt;
    const RhythmTime source = std::max(time + musicLead_, RhythmTime{});
    std::optional<ContinuingMusic> music =
        router_.ReleaseMusic(*musicPath_, static_cast<std::uint64_t>(source.count()), rate);
    musicRegistered_ = false;
    return music;
}

void GameplayAudioSession::Fail()
{
    router_.FadeOutMusicAndStopSamples(MusicFailFadeSeconds);
    router_.PlayNow(std::span<const AudioCueRequest>{&fail_, 1});
}

void GameplayAudioSession::PlayWithoutMusic(std::string reason)
{
    router_.DropMusic();
    musicRegistered_ = false;
    if (!musicWarning_)
    {
        const std::string file = musicPath_ ? utf8::PathToUtf8Lossy(musicPath_->filename()) : std::string{};
        musicWarning_ = file + ": " + std::move(reason);
    }
}

AudioResourceState GameplayAudioSession::PrepareResourcesWithoutFailedMusic()
{
    const auto prepared = router_.PrepareResources();
    // The same poll told the music's failure (MusicError) without failing the resources.
    if (musicRegistered_ && !router_.MusicError().empty())
        PlayWithoutMusic(std::string(router_.MusicError()));
    return prepared;
}

AudioResourceState GameplayAudioSession::PollResourcesNow()
{
    if (!error_.empty())
        return AudioResourceState::Failed;
    return PrepareResourcesWithoutFailedMusic();
}

AudioResourceState GameplayAudioSession::PollResources(const double totalSeconds)
{
    if (resources_ != AudioResourceState::Loading)
        return resources_;
    if (!registered_ || totalSeconds < nextPoll_)
        return AudioResourceState::Loading;
    nextPoll_ = totalSeconds + PollIntervalSeconds;
    const auto prepared = PrepareResourcesWithoutFailedMusic();
    resources_ = prepared == AudioResourceState::Failed || !error_.empty() ? AudioResourceState::Failed
                                                                               : prepared;
    return resources_;
}

void GameplayAudioSession::RestartResourcePolling() noexcept
{
    resources_ = AudioResourceState::Loading;
    nextPoll_ = 0;
}

AudioResourceState GameplayAudioSession::PrepareMusicAt(const double totalSeconds, const RhythmTime time,
                                                           const bool skipMusic)
{
    if (totalSeconds < nextPoll_)
        return AudioResourceState::Loading;
    nextPoll_ = totalSeconds + PollIntervalSeconds;
    if (skipMusic || !musicRegistered_)
        return AudioResourceState::Ready;
    const auto prepared = router_.PrepareMusicAt(time + musicLead_);
    if (prepared != AudioResourceState::Failed)
        return prepared;
    // A music file that cannot be prepared (also on Resume or Rewind) leaves the attempt silent instead of stopped.
    // The reason is copied: dropping the music clears it.
    PlayWithoutMusic(std::string(router_.MusicError()));
    return AudioResourceState::Ready;
}

bool GameplayAudioSession::StartPreparedMusic(const RhythmTime time, const RhythmTimer &timer)
{
    // The prepared source starts at source 0 for negative positions; that source position
    // sounds at chart time (source - lead).
    const auto sourceStart = std::max(time + musicLead_, RhythmTime{});
    if (!musicRegistered_ || router_.StartPreparedMusic(sourceStart - musicLead_, timer))
        return true;
    PlayWithoutMusic(std::string(router_.MusicError()));
    return true;
}

void GameplayAudioSession::SeekMetronome(const std::span<const MetronomeBeat> beats, const RhythmTime time) noexcept
{
    metronomeCursor_.Seek(beats, &MetronomeBeat::time, time);
}

void GameplayAudioSession::ScheduleMetronome(const std::span<const MetronomeBeat> beats, const RhythmTime time,
                                             const double playbackRate, const RhythmTimer &timer)
{
    metronomeCursor_.Advance(beats, &MetronomeBeat::time, time, playbackRate,
                             [&](const MetronomeBeat &beat)
                             {
                                 AudioCueRequest &cue = beat.accent ? metronomeAccent_ : metronomeBeat_;
                                 cue.timelineTime = beat.time;
                                 router_.Schedule(std::span<const AudioCueRequest>{&cue, 1}, timer);
                             });
}

void GameplayAudioSession::SeekKnownCues(const RhythmTime time) noexcept
{
    knownCursor_.Seek(knownCues_, &AudioCueRequest::timelineTime, time);
}

void GameplayAudioSession::ScheduleKnownCues(const RhythmTime time, const double playbackRate,
                                             const RhythmTimer &timer, AutomationPlayback &automation)
{
    knownCursor_.Advance(knownCues_, &AudioCueRequest::timelineTime, time, playbackRate,
                         [&](const AudioCueRequest &cue)
                         {
                             router_.Schedule(std::span<const AudioCueRequest>{&cue, 1}, timer,
                                              automation.Evaluate(cue.timelineTime));
                         });
}

void GameplayAudioSession::ReschedulePending(const std::span<const MetronomeBeat> beats, const RhythmTimer &timer)
{
    const std::uint64_t mixed = router_.CancelPending();
    // The first item the mixer has not reached, by the same clock and mapping its start was scheduled with.
    const auto pending = [&](const RhythmTime at) { return timer.ToDspClock(at) > mixed; };
    const auto firstPending = [&](const auto items, const auto timeOf)
    {
        const auto found = std::ranges::partition_point(items, [&](const RhythmTime at) { return !pending(at); }, timeOf);
        return found != items.end() ? std::invoke(timeOf, *found) : RhythmTime::max();
    };
    SeekMetronome(beats, firstPending(beats, &MetronomeBeat::time));
    SeekKnownCues(firstPending(knownCues_, &AudioCueRequest::timelineTime));
}

std::string_view GameplayAudioSession::Error() const noexcept
{
    return router_.LastError().empty() ? std::string_view{error_} : router_.LastError();
}

void GameplayAudioSession::LogCueCounts() const noexcept
{
    const auto &counts = router_.Counts();
    if (counts.requested == 0)
        return;
    // No memory here ends the process (noexcept: std::terminate, then the crash dump).
    game_log::Write(std::format("audio cues: {} cues, {} new voices, {} restarts, {} skipped in the same mix, "
                                "{} unregistered, {} failed",
                                counts.requested, counts.newVoices, counts.restarts, counts.sameMixSkips,
                                counts.unregistered, counts.failed));
}

void GameplayAudioSession::Shutdown() noexcept
{
    LogCueCounts();
    registered_ = false;
    RestartResourcePolling();
    router_.Shutdown();
    musicRegistered_ = false;
    metronomeCursor_ = {};
    knownCursor_ = {};
}

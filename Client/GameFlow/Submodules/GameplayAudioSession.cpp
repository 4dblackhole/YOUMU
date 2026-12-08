#include "GameFlow/Submodules/GameplayAudioSession.h"
#include "App/MusicLoadMode.h"
#include "App/AssetPaths.h"
#include "Diagnostics/GameLog.h"
#include "Presentation/ModePresentation.h"

#include <algorithm>
#include <exception>
#include <format>
#include <map>
#include <vector>

using namespace PhantomCore;

namespace
{
    // Each skin file is decoded once and shared by its sound ids. A missing file
    // does not stop the others; the first failure is reported to the Scene.
    void RegisterModeHitSounds(GameplayAudioRouter &router, const SkinSetSelection &skin,
                               const ModePresentation &presentation, std::string &errorMessage)
    {
        std::string firstError;
        for (const ModeHitSoundFile &sound : presentation.hitSounds)
        {
            const std::vector<SoundId> ids(sound.soundIds.begin(), sound.soundIds.end());
            std::string registrationError;
            if (!router.RegisterSoundAliases(ids, ModeHitSound(skin, presentation.hitSoundFolder, sound.file),
                                             registrationError, AudioLoadMode::SampleAsync) &&
                firstError.empty())
            {
                firstError = ids.front() + ": " + registrationError;
            }
        }
        errorMessage = std::move(firstError);
    }
} // namespace

void GameplayAudioSession::Register(AudioSystem &audio, const PlaySession &session,
                                    const GameplayLaunchRequest &request)
{
    registered_ = true;
    error_.clear();
    musicWarning_.reset();
    musicFile_ = request.musicPath.filename();
    musicPath_ = request.musicPath;
    std::string initializationError;
    if (!router_.Initialize(audio, initializationError))
    {
        error_ = initializationError;
        return;
    }
    router_.SetVolumes(request.volumes.Music(), request.volumes.Effects());

    std::string hitSoundError;
    if (const auto *presentation = FindModePresentation(session.InputLayout().modeId))
        RegisterModeHitSounds(router_, *skin_, *presentation, hitSoundError);
    router_.PrepareAutomation(session.Effects());

    // Decode chart resources once on session entry, never on a key press.
    // Indices resolving to the same file share one sample/channel.
    std::map<std::filesystem::path, std::vector<SoundId>> chartSounds;
    for (const auto &[id, path] : session.HitSoundFiles())
        chartSounds[path].push_back(id);
    for (const auto &[path, ids] : chartSounds)
    {
        std::string error;
        if (!router_.RegisterSoundAliases(ids, path, error, AudioLoadMode::SampleAsync) && hitSoundError.empty())
            hitSoundError = ids.front() + ": " + error;
    }

    if (session.Options().metronome)
    {
        std::string error;
        for (const bool accent : {false, true})
            if (!router_.RegisterSound(accent ? "Gameplay.Metronome.Accent" : "Gameplay.Metronome.Beat",
                EditorSound(*skin_, accent ? L"MetronomeAccent.wav" : L"MetronomeBeat.wav"),
                AudioLoadMode::SampleAsync, error, false)
                && hitSoundError.empty()) hitSoundError = error;
    }
    std::string musicError;
    if (!request.musicPath.empty())
        musicRegistered_ = router_.RegisterSound("Music.Track", request.musicPath, MusicLoadMode(request.musicLoading),
                                                 musicError);
    if (!musicError.empty())
        PlayWithoutMusic(musicError);
    // Also sets the hit sounds' pitch; it fails only when the music's time-stretch cannot be prepared.
    if (!router_.ConfigurePlayback(session.Options(), musicError))
        PlayWithoutMusic(musicError);
    error_ = hitSoundError;
}

std::optional<ContinuingMusic> GameplayAudioSession::ReleaseMusic(const RhythmTime time, const double rate)
{
    if (!musicRegistered_)
        return std::nullopt;
    const RhythmTime source = std::max(time + musicLead_, RhythmTime{});
    std::optional<ContinuingMusic> music =
        router_.ReleaseMusic(musicPath_, static_cast<std::uint64_t>(source.count()), rate);
    musicRegistered_ = false;
    return music;
}

void GameplayAudioSession::PlayWithoutMusic(std::string reason)
{
    router_.DropMusic();
    musicRegistered_ = false;
    if (!musicWarning_)
        musicWarning_ = game_log::ToUtf8(musicFile_.wstring()) + ": " + std::move(reason);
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
    metronomeCursor_ = static_cast<std::size_t>(std::ranges::lower_bound(beats, time, {}, &MetronomeBeat::time) -
                                                beats.begin());
}

void GameplayAudioSession::ScheduleMetronome(const std::span<const MetronomeBeat> beats, const RhythmTime time,
                                             const double playbackRate, const RhythmTimer &timer)
{
    const auto horizon = time + RhythmDuration{static_cast<RhythmDuration::rep>(100'000 * playbackRate)};
    while (metronomeCursor_ < beats.size() && beats[metronomeCursor_].time <= horizon)
    {
        const auto &beat = beats[metronomeCursor_++];
        // Missed update deadlines never cause a burst of catch-up clicks.
        if (beat.time < time) continue;
        AudioCueRequest &cue = beat.accent ? metronomeAccent_ : metronomeBeat_;
        cue.timelineTime = beat.time;
        router_.Schedule(std::span<const AudioCueRequest>{&cue, 1}, timer);
    }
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
    try
    {
        game_log::Write(std::format("audio cues: {} cues, {} new voices, {} restarts, {} skipped in the same mix, "
                                    "{} unregistered, {} failed",
                                    counts.requested, counts.newVoices, counts.restarts, counts.sameMixSkips,
                                    counts.unregistered, counts.failed));
    }
    catch (const std::exception &) // style-allow(catch): a log line that cannot be built is dropped; shutdown goes on.
    {
    }
}

void GameplayAudioSession::Shutdown() noexcept
{
    LogCueCounts();
    registered_ = false;
    RestartResourcePolling();
    router_.Shutdown();
    musicRegistered_ = false;
    metronomeCursor_ = 0;
}

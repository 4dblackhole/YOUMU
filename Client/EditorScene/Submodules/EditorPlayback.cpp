#include "EditorPlayback.h"
#include "EditorTime.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>

using namespace PhantomCore;

namespace
{

    using Time = RhythmTime;
    constexpr Time Lead{20'000};
    // The failure a backend call reported, or nothing when it succeeded.
    std::optional<EditorMessage> Failure(std::optional<std::string> failure)
    {
        if (!failure)
            return std::nullopt;
        return failure->empty() ? EditorMessage::Keyed("Editor.errors.audioFailed") : EditorMessage::Literal(*failure);
    }
    // The reason a call that makes something gave instead, as Failure says it; none when it made it.
    template <class T> std::optional<EditorMessage> Failure(const std::variant<T, std::string> &made)
    {
        const auto *const reason = std::get_if<std::string>(&made);
        return Failure(reason != nullptr ? std::optional<std::string>(*reason) : std::nullopt);
    }
    Time BoundedTime(long double microseconds) noexcept
    {
        if (microseconds >= static_cast<long double>(Time::max().count()))
            return Time::max();
        if (microseconds <= static_cast<long double>(Time::min().count()))
            return Time::min();
        return Time{static_cast<Time::rep>(microseconds)};
    }
    // The voice an optional playback ID names; null when there is none or the manager let it go.
    AudioVoice *FindVoice(AudioPlaybackManager &voices, const std::optional<AudioPlaybackId> id) noexcept
    {
        return id ? voices.FindVoice(*id) : nullptr;
    }
    // Pauses the playback when the step it guards does not finish, also when a native call throws out of it.
    class PauseUnlessFinished final
    {
      public:
        explicit PauseUnlessFinished(EditorPlayback &playback) noexcept : playback_(playback) {}
        PauseUnlessFinished(const PauseUnlessFinished &) = delete;
        PauseUnlessFinished &operator=(const PauseUnlessFinished &) = delete;
        ~PauseUnlessFinished()
        {
            if (!finished_)
                playback_.Pause();
        }
        void Finished() noexcept { finished_ = true; }

      private:
        EditorPlayback &playback_; // The caller's own playback, which outlives this guard on its stack.
        bool finished_{};
    };
} // namespace

std::optional<EditorMessage> EditorPlayback::Toggle()
{
    if (wanted_)
    {
        Pause();
        return std::nullopt;
    }
    if (!audio_ || !audio_->IsInitialized())
        return EditorMessage::Keyed("Editor.errors.audioNotInitialized");
    error_.reset();
    wanted_ = true;
    return std::nullopt;
}

void EditorPlayback::UpdatePosition()
{
    // The anchor is a clock snapshot, so the cursor is read from one too. The
    // raw mixer clock steps per mixer wake and would let a re-anchor move the
    // cursor backwards; it only answers whether a scheduled start was mixed.
    if (anchor_ && audio_)
        position_ = PositionAtDsp(*anchor_, audio_->CaptureClockSnapshot().dspClock);
}

Time EditorPlayback::PositionAtDsp(const PlaybackAnchor &anchor, const std::uint64_t dspClock) const noexcept
{
    const auto elapsed = std::max(Time{}, clock_.FromDspClock(dspClock));
    return BoundedTime(static_cast<long double>(anchor.startPosition.count()) + elapsed.count() * rate_);
}

std::uint64_t EditorPlayback::DspClockAt(const PlaybackAnchor &anchor, const Time time) const noexcept
{
    // The shared rhythm clock represents real elapsed time here. Only this
    // editor transport converts between that duration and source/chart time.
    const auto elapsed =
        BoundedTime((static_cast<long double>(time.count()) - anchor.startPosition.count()) / rate_);
    return clock_.ToDspClock(elapsed);
}

std::optional<EditorMessage> EditorPlayback::AdjustTrackRates(const double rate, const std::uint64_t mixedDspClock)
{
    for (auto &[path, track] : tracks_)
    {
        auto *voice = FindVoice(voices_, track.voice);
        if (!voice || !voice->IsPlaying())
            continue;
        if (track.scheduledDspClock && *track.scheduledDspClock > mixedDspClock)
        {
            const auto scheduled = *track.scheduledDspClock;
            // The queued hit has not sounded. Cancel and queue that same cue
            // again under the new clock mapping; never repeat an audible hit.
            if (auto failed = Failure(voices_.Stop(*track.voice)))
                return failed;
            track.voice.reset();
            track.scheduledDspClock.reset();
            // The mixer can advance during native control calls. Do not replay
            // a deadline already crossed by the time Stop completes.
            if (track.cursor && scheduled > audio_->DspClock())
                --track.cursor;
        }
        else if (auto failed = Failure(voice->SetPitch(static_cast<float>(rate))))
            return failed;
    }
    return std::nullopt;
}

std::optional<EditorMessage> EditorPlayback::SetRate(const double rate)
{
    if (!std::isfinite(rate) || rate < MinimumRate || rate > MaximumRate)
        return EditorMessage::Keyed("Editor.errors.playbackRate");
    if (rate == rate_)
        return std::nullopt;
    if (!anchor_ || !audio_)
    {
        rate_ = rate;
        return std::nullopt;
    }
    // A native failure stops playback and reports why; a rate it could not apply is not published.
    PauseUnlessFinished guard(*this);
    auto failed = Retime(rate);
    guard.Finished();
    if (failed)
        Pause();
    return failed;
}

std::optional<EditorMessage> EditorPlayback::Retime(const double rate)
{
    const auto snapshot = audio_->CaptureClockSnapshot();
    const auto position = PositionAtDsp(*anchor_, snapshot.dspClock);
    auto *musicVoice = FindVoice(voices_, musicVoice_);
    if (musicVoice && musicVoice->IsPlaying())
        if (auto failed = Failure(musicVoice->SetPitch(static_cast<float>(rate))))
            return failed;

    // Preserve source time without seeking the music channel. An initial
    // scheduled start stays in the future until its existing lead expires.
    position_ = anchor_->startPosition = position;
    rate_ = rate;
    anchor_->dspClock = std::max(anchor_->dspClock, snapshot.dspClock);
    clock_.AnchorDspClock(Time{}, anchor_->dspClock, snapshot.sampleRate);
    if (musicVoice && musicVoice->IsPlaying() && position_ < Time{})
        if (auto failed = Failure(musicVoice->SetDelay(DspClockAt(*anchor_, Time{}), std::nullopt)))
            return failed;
    // Retiming music precedes native Stop calls, which can let the mixer
    // cross a formerly queued hit's deadline while they execute. Whether a
    // hit was mixed is a raw-clock question: the snapshot can lead it.
    return AdjustTrackRates(rate, audio_->DspClock());
}

void EditorPlayback::StopVoices() noexcept
{
    voices_.StopAll();
    musicVoice_.reset();
    anchor_.reset();
    primed_ = musicPositioned_ = false;
    for (auto &[path, track] : tracks_)
    {
        track.voice.reset();
        track.scheduledDspClock.reset();
    }
}

void EditorPlayback::Pause() noexcept
{
    UpdatePosition();
    try
    {
        if (auto failed = PauseVoices())
        {
            StopVoices();
            error_ = std::move(*failed);
        }
    }
    // style-allow(catch): Pause is noexcept; a native call that throws (a lost device) stops the voices.
    catch (const std::exception &error)
    {
        StopVoices();
        error_ = EditorMessage::Literal(error.what());
    }
    wanted_ = false;
}

std::optional<EditorMessage> EditorPlayback::PauseVoices()
{
    if (auto *voice = FindVoice(voices_, musicVoice_); voice && voice->IsPlaying())
        if (auto failed = voice->SetPaused(true); failed && voice->IsPlaying())
            return Failure(std::move(failed));
    for (auto &[path, track] : tracks_)
    {
        if (FindVoice(voices_, track.voice))
            if (auto failed = Failure(voices_.Stop(*track.voice)))
                return failed;
        track.voice.reset();
        track.scheduledDspClock.reset();
    }
    anchor_.reset();
    primed_ = musicPositioned_ = false;
    return std::nullopt;
}

std::optional<EditorMessage> EditorPlayback::Seek(const Time time)
{
    if (time <= Time::min() + Lead || time >= Time::max() - Lead)
        return EditorMessage::Keyed("Editor.errors.schedulingMargin");
    if (auto failed = PauseVoices())
        return failed;
    position_ = time;
    // Re-anchor and re-prime from the new position on the next Update.
    // Preserve the playing/paused intent even during an async stream seek.
    return std::nullopt;
}

void EditorPlayback::ClearSources() noexcept
{
    StopVoices();
    // A source still decoding stops now instead of finishing work nobody uses (risk report item 8).
    const auto retire = [this](std::shared_ptr<AudioClip> clip)
    {
        if (audio_)
            audio_->DiscardClip(std::move(clip));
    };
    retire(std::move(music_));
    for (auto &[path, track] : tracks_)
        retire(std::move(track.clip));
    tracks_.clear();
    soundPaths_.clear();
    filesRevision_.reset();
    cueRevision_.reset();
    musicDuration_.reset();
}

std::optional<EditorMessage> EditorPlayback::LoadSources(const std::map<std::string, std::filesystem::path> &files,
                                                         const std::uint64_t revision)
{
    UpdatePosition();
    ClearSources();
    musicWarning_.reset();
    // The background sound is optional: without it, or when it does not load, the same clock plays the notes'
    // sounds alone.
    if (const auto music = files.find("Music"); music != files.end())
    {
        auto loaded = audio_->LoadSound(music->second, musicMode_);
        if (const auto *const reason = std::get_if<std::string>(&loaded))
            DropMusic(reason->empty() ? EditorMessage::Keyed("Editor.errors.musicDidNotOpen")
                                      : EditorMessage::Literal(*reason));
        else
            music_ = std::get<std::unique_ptr<AudioClip>>(std::move(loaded));
    }
    // Alias IDs for one sample share a clip and a bounded native voice.
    for (const auto &[sound, path] : files)
    {
        if (sound == "Music")
            continue;
        soundPaths_[sound] = path;
        auto &track = tracks_[path];
        if (!track.clip)
        {
            auto loaded = audio_->LoadSound(path, AudioLoadMode::Sample);
            if (auto failed = Failure(loaded))
                return failed;
            track.clip = std::get<std::unique_ptr<AudioClip>>(std::move(loaded));
        }
    }
    filesRevision_ = revision;
    return std::nullopt;
}

std::optional<EditorMessage> EditorPlayback::UpdateCues(const std::vector<AudioMarker> &markers,
                                                        const std::uint64_t revision)
{
    for (auto &[path, track] : tracks_)
    {
        if (FindVoice(voices_, track.voice))
        {
            if (auto failed = Failure(voices_.Stop(*track.voice)))
                return failed;
        }
        track.voice.reset();
        track.scheduledDspClock.reset();
        track.times.clear();
    }
    for (const auto &marker : markers)
    {
        const auto path = soundPaths_.find(marker.sound);
        if (path == soundPaths_.end())
            return EditorMessage::Keyed("Editor.errors.hitSoundNoFile", {EditorMessage::Literal(marker.sound)});
        tracks_.at(path->second).times.push_back(Microseconds(marker.seconds * 1000.0));
    }
    for (auto &[path, track] : tracks_)
    {
        std::ranges::sort(track.times);
        // Cues of one file at one time sound as one, as play merges them in one mixer period (PERF-01): a big
        // note's two hits resolved to the same chart hit sound would otherwise start the sample twice.
        const auto duplicates = std::ranges::unique(track.times);
        track.times.erase(duplicates.begin(), duplicates.end());
        track.cursor = static_cast<std::size_t>(std::lower_bound(track.times.begin(), track.times.end(), position_) -
                                                track.times.begin());
    }
    cueRevision_ = revision;
    return std::nullopt;
}

std::optional<EditorMessage> EditorPlayback::PrimeMusic()
{
    if (music_)
    {
        auto prepared = PrepareMusicVoice();
        if (auto *const failed = std::get_if<EditorMessage>(&prepared))
            DropMusic(std::move(*failed));
        else if (!std::get<bool>(prepared))
            return std::nullopt; // The clip is still loading.
    }
    primed_ = true;
    return std::nullopt;
}

std::variant<bool, EditorMessage> EditorPlayback::PrepareMusicVoice()
{
    auto status = music_->Poll();
    if (auto *const reason = std::get_if<std::string>(&status))
        return EditorMessage::Literal(std::move(*reason));
    if (std::get<AudioClipLoadState>(status) == AudioClipLoadState::Loading)
        return false;
    const auto sourceDuration = music_->GetDurationMicroseconds();
    if (auto failed = Failure(sourceDuration))
        return *failed;
    const std::uint64_t duration = std::get<std::uint64_t>(sourceDuration);
    if (duration == 0 || duration > static_cast<std::uint64_t>(Time::max().count()))
        return EditorMessage::Keyed("Editor.errors.musicDurationRange");
    musicDuration_ = Time{static_cast<Time::rep>(duration)};
    if (position_ >= *musicDuration_)
        return true;
    auto *voice = FindVoice(voices_, musicVoice_);
    if (voice && voice->IsPlaying())
        return true;
    if (voice)
        if (auto failed = Failure(voices_.Stop(*musicVoice_)))
            return *failed;
    AudioPlaybackSettings settings;
    settings.volume = musicVolume_;
    settings.pitch = static_cast<float>(rate_);
    settings.startPaused = true;
    settings.startPositionMicroseconds = static_cast<std::uint64_t>(std::max(position_, Time{}).count());
    const auto played = voices_.Play(music_, settings, nullptr);
    if (auto failed = Failure(played))
    {
        musicVoice_.reset();
        return *failed;
    }
    musicVoice_ = std::get<AudioPlaybackId>(played);
    musicPositioned_ = true;
    return true;
}

void EditorPlayback::DropMusic(EditorMessage reason)
{
    if (FindVoice(voices_, musicVoice_))
    {
        static_cast<void>(voices_.Stop(*musicVoice_));
    }
    musicVoice_.reset();
    musicPositioned_ = false;
    musicDuration_.reset();
    // A clip still decoding stops now, as in ClearSources.
    if (audio_)
        audio_->DiscardClip(std::move(music_));
    music_.reset();
    if (!musicWarning_)
        musicWarning_ = EditorMessage::Keyed("Editor.errors.musicWarning", {std::move(reason)});
}

std::variant<bool, EditorMessage> EditorPlayback::BeginPreparedPlayback()
{
    auto status = music_ ? music_->Poll() : AudioClipStatus{AudioClipLoadState::Ready};
    if (auto *const reason = std::get_if<std::string>(&status))
    {
        // Music that fails to load lets the music go; the hit sounds start alone.
        DropMusic(EditorMessage::Literal(std::move(*reason)));
        status = AudioClipLoadState::Ready;
    }
    if (std::get<AudioClipLoadState>(status) == AudioClipLoadState::Loading)
        return false;
    if (MusicSounds())
    {
        auto positioned = PositionMusicVoice();
        if (auto *const failed = std::get_if<EditorMessage>(&positioned))
            DropMusic(std::move(*failed));
        else if (!std::get<bool>(positioned))
            return false;
    }
    const auto snapshot = audio_->CaptureClockSnapshot();
    if (snapshot.sampleRate <= 0)
        return EditorMessage::Keyed("Editor.errors.mixerNoClock");
    const auto leadSamples = static_cast<std::uint64_t>(snapshot.sampleRate / 50);
    // Published as anchor_ only once every native call below has succeeded.
    const PlaybackAnchor anchor{position_, snapshot.dspClock + leadSamples};
    clock_.Start(snapshot.performanceCounterTicks, snapshot.performanceCounterFrequency);
    clock_.AnchorDspClock(Time{}, anchor.dspClock, snapshot.sampleRate);
    if (MusicSounds())
        if (auto failed = StartMusicVoice(anchor))
            DropMusic(std::move(*failed));
    for (auto &[path, track] : tracks_)
        track.cursor = static_cast<std::size_t>(std::lower_bound(track.times.begin(), track.times.end(), position_) -
                                                track.times.begin());
    anchor_ = anchor;
    return true;
}

std::variant<bool, EditorMessage> EditorPlayback::PositionMusicVoice()
{
    if (!musicPositioned_)
    {
        AudioPlaybackSettings settings;
        settings.volume = musicVolume_;
        settings.pitch = static_cast<float>(rate_);
        settings.startPaused = true;
        settings.startPositionMicroseconds = static_cast<std::uint64_t>(std::max(position_, Time{}).count());
        if (auto failed = Failure(voices_.Restart(*musicVoice_, settings, nullptr)))
            return *failed;
        musicPositioned_ = true;
        return false; // Anchor on a later poll, after the requested seek.
    }
    auto *voice = FindVoice(voices_, musicVoice_);
    if (!voice)
        return EditorMessage::Keyed("Editor.errors.musicVoiceStopped");
    auto prepared = voice->PreparationState();
    if (auto *const reason = std::get_if<std::string>(&prepared))
        return EditorMessage::Literal(std::move(*reason));
    return std::get<AudioPreparationState>(prepared) != AudioPreparationState::Loading;
}

std::optional<EditorMessage> EditorPlayback::StartMusicVoice(const PlaybackAnchor &anchor)
{
    auto *voice = FindVoice(voices_, musicVoice_);
    if (!voice)
        return EditorMessage::Keyed("Editor.errors.musicVoiceStopped");
    if (auto failed = Failure(voice->SetPitch(static_cast<float>(rate_))))
        return failed;
    if (auto failed = Failure(voice->SetDelay(DspClockAt(anchor, std::max(position_, Time{})), std::nullopt)))
        return failed;
    return Failure(voice->SetPaused(false));
}

std::optional<EditorMessage> EditorPlayback::ScheduleHitSounds()
{
    const auto sourceLead = BoundedTime(Lead.count() * rate_);
    const auto windowBegin = BoundedTime(static_cast<long double>(position_.count()) - sourceLead.count());
    const auto windowEnd = BoundedTime(static_cast<long double>(position_.count()) + sourceLead.count());
    for (auto &[path, track] : tracks_)
    {
        if (track.scheduledDspClock && *track.scheduledDspClock > audio_->DspClock())
            continue; // Never overwrite a sample that has not started yet.
        if (track.cursor == track.times.size())
            continue;
        // A suspended UI/modal interval cannot be replayed retroactively.
        // Binary-search past expired cues instead of producing a catch-up burst.
        const auto first = track.times.begin() + static_cast<std::ptrdiff_t>(track.cursor);
        track.cursor = static_cast<std::size_t>(std::lower_bound(first, track.times.end(), windowBegin) -
                                                track.times.begin());
        if (track.cursor == track.times.size() || track.times[track.cursor] > windowEnd)
            continue;
        const auto time = track.times[track.cursor++];
        AudioPlaybackSettings settings;
        settings.volume = effectsVolume_;
        settings.pitch = static_cast<float>(rate_);
        settings.startDspClock = DspClockAt(*anchor_, time);
        if (FindVoice(voices_, track.voice))
        {
            if (auto failed = Failure(voices_.Restart(*track.voice, settings, nullptr)))
                return failed;
        }
        else
        {
            const auto played = voices_.Play(track.clip, settings, nullptr);
            if (auto failed = Failure(played))
            {
                track.voice.reset();
                return failed;
            }
            track.voice = std::get<AudioPlaybackId>(played);
        }
        track.scheduledDspClock = settings.startDspClock;
    }
    return std::nullopt;
}

std::optional<EditorMessage> EditorPlayback::Advance(const std::map<std::string, std::filesystem::path> &files,
                                                     const std::uint64_t filesRevision,
                                                     const std::vector<AudioMarker> &markers,
                                                     const std::uint64_t documentRevision, const Time chartEnd)
{
    if (filesRevision_ != filesRevision)
        if (auto failed = LoadSources(files, filesRevision))
            return failed;
    if (cueRevision_ != documentRevision)
        if (auto failed = UpdateCues(markers, documentRevision))
            return failed;
    if (!primed_)
        if (auto failed = PrimeMusic())
            return failed;
    if (!primed_)
        return std::nullopt;
    end_ = std::max(musicDuration_.value_or(Time{}), chartEnd);
    if (!anchor_)
    {
        // The grid goes on past the end: there is nothing to play there, and the cursor stays.
        if (position_ >= end_)
        {
            Pause();
            return std::nullopt;
        }
        const auto began = BeginPreparedPlayback();
        if (const auto *failed = std::get_if<EditorMessage>(&began))
            return *failed;
        if (!std::get<bool>(began))
            return std::nullopt;
    }
    UpdatePosition();
    if (position_ >= end_)
    {
        Pause();
        position_ = end_;
    }
    else if (auto failed = ScheduleHitSounds())
        return failed;
    voices_.Update();
    return std::nullopt;
}

void EditorPlayback::Update(const std::map<std::string, std::filesystem::path> &files,
                            const std::uint64_t filesRevision, const std::vector<AudioMarker> &markers,
                            const std::uint64_t documentRevision, const Time chartEnd)
{
    if (!wanted_)
        return;
    // A failed step stops playback and keeps its reason; the workspace shows it in the status line.
    std::optional<EditorMessage> failed;
    try
    {
        failed = Advance(files, filesRevision, markers, documentRevision, chartEnd);
    }
    // style-allow(catch): the engine decoder throws on a sound file it cannot decode.
    catch (const std::exception &error)
    {
        failed = EditorMessage::Literal(error.what());
    }
    if (!failed)
        return;
    Pause();
    error_ = std::move(*failed);
}

void EditorPlayback::Shutdown() noexcept
{
    wanted_ = false;
    ClearSources();
    audio_.Reset();
    clock_.Stop();
}

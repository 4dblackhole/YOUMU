#pragma once

#include "PhantomCore.h"

#include "App/FileProgress.h"
#include "Audio/ContinuingMusic.h"
#include "Audio/SampleRestartGate.h"
#include "Mode/PlayGameMode.h"
#include "Time/RhythmTimer.h"

#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// How far the sounds a play needs are. Failed: the owner's error line says why.
enum class AudioResourceState : std::uint8_t
{
    Loading,
    Ready,
    Failed,
};

class GameplayAudioRouter final
{
public:
    explicit GameplayAudioRouter(
        PhantomCore::AudioPlaybackManager& playback) noexcept;
    ~GameplayAudioRouter();

    GameplayAudioRouter(const GameplayAudioRouter&) = delete;
    GameplayAudioRouter& operator=(const GameplayAudioRouter&) = delete;

    // Each of the next calls returns why it failed, or nothing.
    [[nodiscard]] std::optional<std::string> Initialize(PhantomCore::AudioSystem& audioSystem);
    void Shutdown() noexcept;
    [[nodiscard]] std::optional<std::string> RegisterSound(SoundId soundId, const std::filesystem::path& path,
                                                           PhantomCore::AudioLoadMode loadMode,
                                                           bool restartWhilePlaying = true);
    [[nodiscard]] std::optional<std::string> RegisterSoundAliases(
        std::span<const SoundId> soundIds, const std::filesystem::path &path,
        PhantomCore::AudioLoadMode loadMode = PhantomCore::AudioLoadMode::Sample);
    // Polls every clip once. A sound that failed to load fails the resources (LastError says which); the music's
    // failure does not: it is kept as MusicError, so the caller can go on without the music.
    AudioResourceState PrepareResources();
    // Why the music did not load, prepare or start (PrepareResources, PrepareMusicAt, StartPreparedMusic); empty
    // while it is fine. Kept apart from LastError, which tells failures that stop play.
    [[nodiscard]] std::string_view MusicError() const noexcept { return musicError_; }
    // Forgets the music clip, its voice and MusicError, so the session plays on without music.
    void DropMusic();
    // The music voice, its clip, the Music bus and that bus's effects leave the router as a finished play's continuing
    // music (with the YME values they had, to ease out); the router plays on without music. Empty without a live music
    // voice and past the music's end.
    [[nodiscard]] std::optional<ContinuingMusic> ReleaseMusic(std::filesystem::path audioPath,
                                                              std::uint64_t sourcePosition, double rate);
    // Sound files ready at the last PrepareResources; a file shared by several sound ids counts once.
    [[nodiscard]] FileProgress LoadedFiles() const noexcept { return loadedFiles_; }
    [[nodiscard]] std::optional<std::string> ConfigurePlayback(const PlayOptions &options);
    // The player's volume: music scales the Music bus, effects every other bus.
    // Chart volume automation multiplies on top of it.
    void SetVolumes(float music, float effects);
    // Extra 0..1 factor on the Music bus only, e.g. while a held restart key fades the screen out.
    void SetMusicFade(float fade);
    // How fast the music plays beside Accelerate, its pitch with it (a replay's speed). The next PrepareMusicAt takes
    // it.
    void SetMusicSpeed(double speed) noexcept { musicSpeed_ = static_cast<float>(speed); }

    // Input-driven cues start immediately. Timeline scheduling remains a
    // separate path for music and other deliberately future playback.
    void PlayNow(std::span<const AudioCueRequest> cues);
    // Starts each cue at its timelineTime on the mixer's clock, on a voice of its own: many starts of one sound can wait
    // at once. A sound that restarts while playing keeps its newest SampleChannelRingSize started voices, as PlayNow's
    // channels do (Update stops older ones), and a start less than ScheduledMergeSeconds after the same sound's last one (same
    // bus, volume and pitch) is not played again. `automation` holds the automation values at the cues' time, for a
    // router whose voices carry the volume (SetVolumeOnVoices).
    void Schedule(std::span<const AudioCueRequest> cues, const RhythmTimer& timer,
                  std::span<const AutomationValue> automation = {});
    // Stops every scheduled voice the mixer has not reached and returns the mixer clock that divides them: the cues at
    // later clocks may be scheduled again.
    std::uint64_t CancelPending();
    // For a play whose hit sounds are all scheduled: the chart's bus volume (#Volume) is given to each voice instead of
    // the bus, so a sound starts with the volume of its own time, whichever frame or mixer block that falls in.
    void SetVolumeOnVoices(bool onVoices) noexcept { volumeOnVoices_ = onVoices; }
    // The values at chart time `time`. Sounds scheduled after it keep the volume they were given.
    void ApplyAutomation(std::span<const AutomationValue> values, RhythmTime time);
    void PrepareAutomation(std::span<const CompiledEffectCommand> commands);
    void StopAllVoices() noexcept;
    // Preserve a live music voice; transient samples must never resume.
    void PauseMusicAndStopSamples();
    // A play that failed (FAIL-01): every sample and scheduled sound stops now, and the Music bus goes silent over
    // `seconds` on the mixer's clock, so the music does not end in a click. The music plays on unheard until it is
    // paused or stopped; that, or its next start, ends the fade.
    void FadeOutMusicAndStopSamples(double seconds);
    AudioResourceState PrepareMusicAt(RhythmTime position);
    // Unpauses the prepared voice so its prepared source position sounds at chart time `sourceStart`.
    bool StartPreparedMusic(RhythmTime sourceStart, const RhythmTimer &timer);
    void ResetAutomation();
    void Update();

    [[nodiscard]] std::string_view LastError() const noexcept;
    // How the cues given to PlayNow and Schedule ended since Initialize. Shutdown writes them to the game log, so a
    // player's report of a missing sound can be checked against what the router did.
    struct CueCounts
    {
        std::uint64_t requested{};
        // Started on a new voice.
        std::uint64_t newVoices{};
        // A sample still playing started over on its voice.
        std::uint64_t restarts{};
        // An immediate restart of the same sample in the mixer period of the last one, which would sound the same
        // (PERF-01), or a scheduled start merged with the one just before it (ScheduledMergeSeconds).
        std::uint64_t sameMixSkips{};
        // No clip is registered for the SoundId.
        std::uint64_t unregistered{};
        // The engine refused the start or the restart.
        std::uint64_t failed{};
    };
    [[nodiscard]] const CueCounts &Counts() const noexcept { return counts_; }

private:
    struct RegisteredSound
    {
        // Shared with AudioPlaybackManager, which keeps the clip of every voice it plays until that voice ends, and
        // with the other SoundIds aliasing the same file; Shutdown hands the last router copy to DiscardClip.
        std::shared_ptr<PhantomCore::AudioClip> clip;
        bool restartWhilePlaying{};
    };

    // Starts of one sound closer than this are heard as one. A fixed time, not a mixer block, so a recorded play sounds
    // the same with every audio buffer.
    static constexpr double ScheduledMergeSeconds = 0.005;

    // What a cue plays: its sound, its settings (without a start) and its bus. busName is the bus's entry of the
    // router's bus names, empty for none.
    struct ResolvedCue
    {
        const RegisteredSound& sound; // style-allow(reference-member): one call
        PhantomCore::AudioPlaybackSettings settings;
        // Shared with buses_ like every voice's: the voice this starts keeps it.
        std::shared_ptr<PhantomCore::AudioBus> bus;
        std::string_view busName;
    };
    // One scheduled voice. volume is the cue's own, without the automation it started with.
    struct ScheduledStart
    {
        PhantomCore::AudioPlaybackId voice{};
        std::uint64_t dspClock{};
        RhythmTime time{};
        std::string_view busName;
        float volume{};
        float pitch{};
    };
    // One sound's scheduled voices in the order they start.
    struct ScheduledVoices
    {
        bool restartWhilePlaying{};
        std::deque<ScheduledStart> starts;
    };

    // Counts the cue; empty when no clip is registered for it.
    [[nodiscard]] std::optional<ResolvedCue> Resolve(const AudioCueRequest& cue);
    // The voice of a new playback, counted and kept for this session; empty when the engine refused it.
    [[nodiscard]] std::optional<PhantomCore::AudioPlaybackId> StartVoice(const ResolvedCue& cue);
    void PlayNow(const AudioCueRequest& cue);
    void Schedule(const AudioCueRequest& cue, const RhythmTimer& timer, std::span<const AutomationValue> automation);
    // Stops what a newer start of the same sound has replaced and forgets voices that ended.
    void UpdateScheduledVoices();
    // Restarts a still-playing sample voice unless restartGate_ drops the request.
    void RestartSample(PhantomCore::AudioPlaybackId id, const ResolvedCue& cue);
    [[nodiscard]] SampleRestartGate::Request RestartRequest(
        PhantomCore::AudioPlaybackId voice, std::string_view busName,
        const PhantomCore::AudioPlaybackSettings& settings) const noexcept;
    [[nodiscard]] PhantomCore::AudioBus* FindBus(
        std::string_view id) noexcept;
    // The prepared music voice, or null when there is none or the manager let it go.
    [[nodiscard]] PhantomCore::AudioVoice* FindMusicVoice() noexcept;
    // PrepareMusicAt's steps: forget a music voice that has stopped, seek the voice kept from an earlier
    // prepare, or start a new paused voice at the source position.
    void DropEndedMusicVoice();
    [[nodiscard]] AudioResourceState PositionMusicVoice(std::uint64_t sourcePosition);
    [[nodiscard]] AudioResourceState StartMusicVoice(
        const std::shared_ptr<PhantomCore::AudioClip>& clip, std::uint64_t sourcePosition);
    [[nodiscard]] PhantomCore::AudioPlaybackSettings PausedMusicSettings(std::uint64_t sourcePosition) const noexcept;
    [[nodiscard]] std::shared_ptr<PhantomCore::AudioBus> MusicBus() const;
    [[nodiscard]] PhantomCore::AudioEffect* EnsureEffect(
        std::string_view busId,
        PhantomCore::AudioEffectType type);
    void ApplyAutomationValue(const AutomationValue& value, RhythmTime time);
    // The chart's volume `volume` of the bus from chart time `time`, for its bus or for its started voices. False when
    // the engine refused it.
    [[nodiscard]] bool ApplyVolumeAutomation(std::string_view busId, float volume, RhythmTime time);
    [[nodiscard]] float BusGain(std::string_view busId) const noexcept;
    // Applies the player's volume times the bus's current automation value.
    void ApplyBusVolume(std::string_view busId, PhantomCore::AudioBus& bus);

    float musicPitch_{1.0F}, hitSoundPitch_{1.0F}, musicSpeed_{1.0F};
    float musicVolume_{1.0F}, effectsVolume_{1.0F}, musicFade_{1.0F};
    // Engine-owned; set by Initialize and null after Shutdown, so it also marks an initialized router. The engine
    // shuts audio down only after the Client's Shutdown has destroyed every Scene and with it this router.
    PhantomCore::Borrowed<PhantomCore::AudioSystem> audioSystem_;
    // SceneGameClient's; declared before its Scenes, so it outlives this router and every play session.
    PhantomCore::Borrowed<PhantomCore::AudioPlaybackManager> playback_;
    // Shared with AudioPlaybackManager, which keeps the bus of every voice it plays until that voice ends, so a bus
    // lives as long as any voice routed through it.
    std::map<std::string, std::shared_ptr<PhantomCore::AudioBus>, std::less<>>
        buses_;
    std::map<std::string, RegisteredSound, std::less<>> clips_;
    FileProgress loadedFiles_;
    std::map<std::string,
        std::map<PhantomCore::AudioEffectType,
            std::unique_ptr<PhantomCore::AudioEffect>>,
        std::less<>> effects_;
    // Only IDs for this play session. Voice ownership belongs to the Client.
    std::vector<PhantomCore::AudioPlaybackId> voices_;
    // Empty while no music voice is prepared or playing.
    std::optional<PhantomCore::AudioPlaybackId> musicVoice_;
    std::string musicError_; // MusicError.
    bool musicPositioned_{};
    bool musicPastEnd_{};
    // The Music bus holds the fade points of FadeOutMusicAndStopSamples.
    bool musicFadedOut_{};
    // Takes those fade points away, so the bus is heard again.
    void EndMusicFadeOut();
    // Stops every voice but the music's and forgets them.
    void StopSamples();
    // Aliased SoundIds share this entry by their common AudioClip address.
    // Sample playback therefore has at most one active native channel per
    // loaded sound resource.
    std::map<const PhantomCore::AudioClip*, PhantomCore::AudioPlaybackId>
        sampleVoices_;
    // Keyed by the voices of sampleVoices_.
    SampleRestartGate restartGate_;
    // By the sound's clip, like sampleVoices_; the voices themselves are in voices_ too.
    std::map<const PhantomCore::AudioClip*, ScheduledVoices> scheduledVoices_;
    bool volumeOnVoices_{};
    // Order a (bus, effect) or (command, bus) key like std::pair, but also take the bus as a string_view, so the
    // per-frame automation lookups build no string.
    struct BypassedEffectLess
    {
        using is_transparent = void;
        using View = std::pair<std::string_view, PhantomCore::AudioEffectType>;
        [[nodiscard]] bool operator()(const View& left, const View& right) const noexcept { return left < right; }
    };
    struct AppliedValueLess
    {
        using is_transparent = void;
        using View = std::pair<EffectCommandType, std::string_view>;
        [[nodiscard]] bool operator()(const View& left, const View& right) const noexcept { return left < right; }
    };

    std::string lastError_;
    CueCounts counts_;
    std::set<std::pair<std::string, PhantomCore::AudioEffectType>, BypassedEffectLess> bypassedEffects_;
    std::map<std::pair<EffectCommandType, std::string>, double, AppliedValueLess> appliedValues_;
};

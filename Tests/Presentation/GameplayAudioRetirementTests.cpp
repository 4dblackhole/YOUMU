#include "../TestFailureReporting.h"
#include "Audio/GameplayAudioRouter.h"
#include "GameFlow/Submodules/GameplayAudioSession.h"
#include "TestAssets.h"
#include "AudioResults.h"
#include "TestAudioBackends.h"
#include "GameFlow/PlayResultSlot.h"
#include "GameScene/MusicSelectScene/Submodules/SongPreviewController.h"
#include "PhantomCore.h"
#include "Presentation/VolumeOverlay.h"
#include "TestAudioMiddleware.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

using namespace PhantomCore;

namespace
{
    // A backend reports a stop it could not make as a value; it does not throw (no memory is a crash).
    enum class StopBehavior { Succeed, Fail };
    struct ClipProbe
    {
        StopBehavior stop{};
        AudioClipStatus state{AudioClipLoadState::Ready};
        bool playing{true};
        float volume{1.0F};
        unsigned destroyed{};
        unsigned cancelled{};
    };
    std::shared_ptr<ClipProbe> nextClip;

    void Check(bool value, const char* message)
    {
        if (!value) throw std::runtime_error(message);
    }

    class ProbeVoice final : public TestAudioVoice
    {
    public:
        explicit ProbeVoice(std::shared_ptr<ClipProbe> probe) : probe_(std::move(probe)) {}
        bool IsPlaying() const noexcept override { return probe_->playing; }
        std::optional<std::string> Restart(const AudioPlaybackSettings &, IAudioBusBackend *) override
        {
            probe_->playing = true;
            return std::nullopt;
        }
        std::optional<std::string> Stop() override
        {
            if (probe_->stop == StopBehavior::Fail)
            {
                return "Injected stop failure";
            }
            probe_->playing = false;
            return std::nullopt;
        }
        std::optional<std::string> SetVolume(float volume) override
        {
            probe_->volume = volume;
            return std::nullopt;
        }

    private:
        std::shared_ptr<ClipProbe> probe_;
    };

    class ProbeClip final : public TestAudioClip
    {
    public:
        explicit ProbeClip(std::shared_ptr<ClipProbe> probe) : TestAudioClip(1'000'000), probe_(std::move(probe)) {}
        ~ProbeClip() override { ++probe_->destroyed; }
        AudioClipStatus Poll() override
        { return probe_->state; }
        std::variant<std::unique_ptr<IAudioVoiceBackend>, std::string> Play(const AudioPlaybackSettings &,
                                                                            IAudioBusBackend *) override
        {
            return std::make_unique<ProbeVoice>(probe_);
        }
        bool CancelLoading() noexcept override
        {
            if (probe_->state != AudioClipStatus{AudioClipLoadState::Loading})
                return false;
            ++probe_->cancelled;
            return true;
        }
    private:
        std::shared_ptr<ClipProbe> probe_;
    };

    unsigned clipsCreated{};
    std::variant<std::unique_ptr<IAudioClipBackend>, std::string> CreateClip(IAudioBackend &,
                                                                             const std::filesystem::path &,
                                                                             AudioLoadMode)
    {
        ++clipsCreated;
        return std::make_unique<ProbeClip>(nextClip);
    }
    // A clip factory that fails without saying why.
    std::variant<std::unique_ptr<IAudioClipBackend>, std::string> CreateNoClip(IAudioBackend &,
                                                                               const std::filesystem::path &,
                                                                               AudioLoadMode)
    {
        return std::string{};
    }

    // The last parameter and bypass of each effect a probe bus added.
    struct EffectState
    {
        float value{};
        bool bypassed{};
    };
    std::map<AudioEffectType, EffectState> effectStates;
    int liveEffects{}, liveBuses{};
    class ProbeEffect final : public IAudioEffectBackend
    {
    public:
        explicit ProbeEffect(AudioEffectType type) : type_(type) { ++liveEffects; }
        ~ProbeEffect() override { --liveEffects; }
        AudioEffectType Type() const noexcept override { return type_; }
        std::optional<std::string> SetBypass(bool bypass) override
        {
            effectStates[type_].bypassed = bypass;
            return std::nullopt;
        }
        std::optional<std::string> SetParameter(AudioEffectParameter, float value) override
        {
            effectStates[type_].value = value;
            return std::nullopt;
        }

    private:
        AudioEffectType type_;
    };

    // Bus volumes by name, as the router sets them, and the mixer clock the bus probe reports (0: unknown).
    std::map<std::string, float, std::less<>> busVolumes;
    std::uint64_t mixerClock{};
    class ProbeBus final : public IAudioBusBackend
    {
    public:
        explicit ProbeBus(std::string name) : name_(std::move(name)) { ++liveBuses; }
        ~ProbeBus() override { --liveBuses; }
        std::string_view Name() const noexcept override { return name_; }
        std::optional<std::string> SetVolume(float volume) override
        {
            busVolumes[name_] = volume;
            return std::nullopt;
        }
        std::optional<std::string> SetPitch(float) override
        {
            return std::nullopt;
        }
        std::optional<std::string> SetMuted(bool) override
        {
            return std::nullopt;
        }
        std::optional<std::string> AddFadePoint(std::uint64_t, float, bool) override
        {
            return std::nullopt;
        }
        std::optional<std::string> ClearFadePoints(std::uint64_t, std::uint64_t) override
        {
            return std::nullopt;
        }
        std::variant<std::unique_ptr<IAudioEffectBackend>, std::string> AddEffect(AudioEffectType type) override
        {
            return std::make_unique<ProbeEffect>(type);
        }

    private:
        std::string name_;
    };
    class BusBackend final : public TestAudioBackend
    {
    public:
        std::string_view Name() const noexcept override { return "Bus probe"; }
        std::optional<std::string> SetOutputBackend(AudioOutputBackend) override
        {
            return std::nullopt;
        }
        std::uint64_t DspClock() const noexcept override { return mixerClock; }
        std::variant<std::unique_ptr<IAudioBusBackend>, std::string> CreateBus(std::string_view name,
                                                                               IAudioBusBackend *) override
        {
            return std::make_unique<ProbeBus>(std::string(name));
        }
    };
    std::unique_ptr<IAudioBackend> CreateBusBackend() { return std::make_unique<BusBackend>(); }

    // The player's music volume scales the Music bus, effects every other bus, under chart automation.
    // A sound the engine cannot load without a message still gives the session a reason (its warning names it);
    // the next sound that loads registers as before.
    void TestLoadFailureWithoutMessage()
    {
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, &CreateBusBackend, &CreateNoClip), error), error.c_str());
        AudioPlaybackManager playback;
        GameplayAudioRouter router(playback);
        error = router.Initialize(audio).value_or(std::string{});
        Check(error.empty(), error.c_str());
        const auto music = router.RegisterSound("Music.Track", "song.ogg", AudioLoadMode::StreamAsync);
        Check(music && !music->empty(), "A music file the engine cannot load without a message still has a reason.");
        const std::array<SoundId, 2> aliases{"Alias.Left", "Alias.Right"};
        const auto hits = router.RegisterSoundAliases(aliases, "don.wav");
        Check(hits && !hits->empty(), "Hit sounds the engine cannot load without a message still have a reason.");
        router.Shutdown();
        // The probe clip the working factory hands out, as the other tests set it.
        nextClip = std::make_shared<ClipProbe>();
        AudioSystem working;
        Check(Done(working.Initialize({}, &CreateBusBackend, &CreateClip), error), error.c_str());
        error = router.Initialize(working).value_or(std::string{});
        Check(error.empty(), error.c_str());
        error = router.RegisterSound("Music.Track", "song.ogg", AudioLoadMode::Sample).value_or(std::string{});
        Check(error.empty(), "After a failed load the same router registers a sound that loads.");
        router.Shutdown();
        nextClip.reset();
    }

    void TestUserVolumes()
    {
        busVolumes.clear();
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, &CreateBusBackend, &CreateClip), error), error.c_str());
        AudioPlaybackManager playback;
        GameplayAudioRouter router(playback);
        Check(router.RegisterSound("Probe.Early", "early.wav", AudioLoadMode::Sample).has_value(),
              "A sound registered before Initialize returns why it was not registered.");
        error = router.Initialize(audio).value_or(std::string{});
        Check(error.empty(), error.c_str());
        Check(router.RegisterSound("", "empty-id.wav", AudioLoadMode::Sample).has_value(),
              "A sound without an id returns why it was not registered.");
        Check(busVolumes.at("Music") == 1 && busVolumes.at("HitSound") == 1, "Buses start at full volume.");
        router.SetVolumes(.5F, .25F);
        Check(busVolumes.at("Music") == .5F && busVolumes.at("HitSound") == .25F && busVolumes.at("TickSound") == .25F,
              "Music volume scales the Music bus and effects volume every other bus.");
        Check(busVolumes.at("UserInputFeedback") == .25F && busVolumes.at("UI") == .25F,
              "Music volume scales the Music bus and effects volume every other bus.");
        const std::array automation{AutomationValue{EffectCommandType::BusVolume, "HitSound", .8}};
        router.ApplyAutomation(automation, RhythmTime{});
        Check(busVolumes.at("HitSound") == .2F, "Chart volume automation multiplies the player's volume.");
        router.SetVolumes(1, .5F);
        Check(busVolumes.at("HitSound") == .4F && busVolumes.at("Music") == 1,
              "A new player volume keeps the bus's current automation value.");
        router.ResetAutomation();
        Check(busVolumes.at("HitSound") == .5F, "Resetting automation returns the bus to the player's volume.");
        Check(!router.Initialize(audio) && busVolumes.at("Music") == 1 && busVolumes.at("TickSound") == .5F,
              "Buses created again keep the player's volume.");
        router.Shutdown();
        audio.Shutdown();
    }

    // A play's audio that is registered again (Retry after a sound or the music did not load) keeps the volumes the
    // player set during the play (Alt+wheel, the options), not the ones the play was launched with: the screen only
    // hands over a volume when it changes, so nothing would set it again.
    void TestRegisteringAgainKeepsVolumes()
    {
        busVolumes.clear();
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, &CreateBusBackend, &CreateClip), error), error.c_str());
        AudioPlaybackManager playback;
        const BuiltInAssets assets = InstallTestAssets();
        const SkinSetSelection skin(assets);
        GameplayAudioSession session(playback, skin);
        // No mode, no chart sounds and no music: only the buses and the play screen's own failure sound are made.
        nextClip = std::make_shared<ClipProbe>();
        PlaySession play;
        Check(!play.SetPlayOptions(PlayOptions{}, 120), "The default options play a 120 BPM chart.");
        GameplayLaunchRequest request;
        request.volumes.music = 50;
        request.volumes.effects = 25;
        const auto buses = [&](const AudioVolumes &volumes) {
            return busVolumes.at("Music") == volumes.Music() && busVolumes.at("HitSound") == volumes.Effects() &&
                   busVolumes.at("UI") == volumes.Effects();
        };
        session.Register(audio, play, request);
        Check(buses(request.volumes), "A play starts at the volumes it was launched with.");
        AudioVolumes changed = request.volumes;
        changed.music = 80;
        changed.effects = 10;
        session.SetVolumes(changed);
        Check(buses(changed), "A volume changed during the play reaches the buses.");
        constexpr int Retries = 20;
        for (int retry = 0; retry < Retries; ++retry)
        {
            session.Register(audio, play, request);
            Check(buses(changed), "Registering again keeps the volumes set during the play.");
        }
        changed.music = 120;
        session.SetVolumes(changed);
        session.Register(audio, play, request);
        Check(buses(changed), "Registering again keeps the latest of several changes.");
        session.Shutdown();
        session.Register(audio, play, request);
        Check(buses(changed), "The volumes also outlast a shutdown of the play's audio.");
        session.Shutdown();
        audio.Shutdown();
    }

    // Alt+wheel on effects while a play session follows the saved volumes (RhythmTestScene::FollowSavedVolumes and
    // EditorScene hand each new AudioVolumes to their router): 100 -> 200 -> 100, a notch at a time, takes the Music
    // bus 1 -> 0.5 -> 1 and keeps the effect buses at full from 100% on.
    void TestFollowedVolumeSteps()
    {
        constexpr int Notches = 20; // 5% each.
        busVolumes.clear();
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, &CreateBusBackend, &CreateClip), error), error.c_str());
        AudioPlaybackManager playback;
        GameplayAudioRouter router(playback);
        error = router.Initialize(audio).value_or(std::string{});
        Check(error.empty(), error.c_str());
        AudioVolumes saved;
        const auto follow = [&](const int notches) {
            saved = StepVolume(saved, VolumeTarget::Effects, notches);
            router.SetVolumes(saved.Music(), saved.Effects());
            const float music = 100.0F / static_cast<float>(saved.effects);
            return std::abs(busVolumes.at("Music") - music) < 1e-6F && busVolumes.at("HitSound") == 1;
        };
        for (int notch = 0; notch < Notches; ++notch)
            Check(follow(1), "Each notch above 100% lowers the music by the effects' ratio.");
        Check(saved.effects == 200 && busVolumes.at("Music") == .5F, "Effects at 200% play the music at half.");
        for (int notch = 0; notch < Notches; ++notch)
            Check(follow(-1), "Each notch back raises the music again.");
        Check(saved == AudioVolumes{} && busVolumes.at("Music") == 1 && busVolumes.at("TickSound") == 1,
              "Back at 100% both play at full, as before.");
        router.Shutdown();
        audio.Shutdown();
    }

    // A started play's Music bus with the YME values a chart might leave at its end: half volume, a 500 Hz low-pass,
    // a 2000 Hz high-pass, a 0.5 reverb send. Music volume 0.8; the probe song is a second long and plays from 0.2 s.
    void StartPlayedMusic(GameplayAudioRouter &router, AudioSystem &audio)
    {
        std::string error;
        error = router.Initialize(audio).value_or(std::string{});
        Check(error.empty(), error.c_str());
        router.SetVolumes(.8F, 1);
        error = router.RegisterSound("Music.Track", "song.ogg", AudioLoadMode::Sample, false).value_or(std::string{});
        Check(error.empty(), error.c_str());
        Check(router.PrepareResources() == AudioResourceState::Ready, "The probe music loads.");
        static_cast<void>(router.PrepareMusicAt(RhythmTime{200'000}));
        const std::array automation{AutomationValue{EffectCommandType::BusVolume, "Music", .5},
                                    AutomationValue{EffectCommandType::LowPassCutoff, "Music", 500},
                                    AutomationValue{EffectCommandType::HighPassCutoff, "Music", 2000},
                                    AutomationValue{EffectCommandType::ReverbSend, "Music", .5}};
        router.ApplyAutomation(automation, RhythmTime{});
    }

    // A completed play's music leaves the router, eases its YME effects back to the original sound through the result
    // screen, and song select takes it over without a new voice; at its end it pauses a second and plays the song
    // again from its start position.
    void TestMusicHandoff()
    {
        busVolumes.clear();
        effectStates.clear();
        auto probe = std::make_shared<ClipProbe>();
        nextClip = probe;
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, &CreateBusBackend, &CreateClip), error), error.c_str());
        AudioPlaybackManager playback;
        GameplayAudioRouter router(playback);
        StartPlayedMusic(router, audio);
        Check(busVolumes.at("Music") == .5F * .8F && effectStates.at(AudioEffectType::LowPass).value == 500,
              "The play leaves its YME values on the Music bus.");

        std::optional<ContinuingMusic> music = router.ReleaseMusic("song.ogg", 200'000, 1.5);
        Check(music.has_value() && music->Playing() && music->AudioPath() == "song.ogg",
              "A playing music voice leaves the router as continuing music.");
        router.Shutdown();
        playback.Update();
        Check(playback.PlaybackCount() == 1 && probe->playing && music->Playing(),
              "The play's shutdown leaves the carried voice playing.");
        Check(busVolumes.at("Music") == .5F * .8F, "The hand-over keeps the music as loud as it was.");

        PlayResultSlot slot;
        slot.PutMusic(std::move(music));
        slot.UpdateMusic(.15, .8F);
        const auto &lowPass = effectStates.at(AudioEffectType::LowPass);
        const float halfway = static_cast<float>(500 * std::sqrt(22'000.0 / 500));
        Check(std::abs(lowPass.value - halfway) < 1 && !lowPass.bypassed,
              "Halfway through the ease the low-pass cutoff stands halfway up in pitch.");
        Check(std::abs(effectStates.at(AudioEffectType::Reverb).value - -60.0F) < .01F,
              "Halfway through the ease the reverb is halfway down in dB.");
        const float highHalfway = static_cast<float>(2000 * std::sqrt(10.0 / 2000));
        Check(std::abs(effectStates.at(AudioEffectType::HighPass).value - highHalfway) < .1F,
              "Halfway through the ease the high-pass cutoff stands halfway down in pitch.");
        Check(std::abs(busVolumes.at("Music") - .75F * .8F) < 1e-6F,
              "Halfway through the ease the volume automation is halfway back to 1.");
        slot.UpdateMusic(.2, .6F);
        const bool filtersOff =
            effectStates.at(AudioEffectType::LowPass).bypassed && effectStates.at(AudioEffectType::HighPass).bypassed;
        Check(filtersOff && effectStates.at(AudioEffectType::Reverb).bypassed,
              "Once eased the effects are bypassed: the original sound.");
        Check(busVolumes.at("Music") == .6F && slot.HasMusic(),
              "Once eased the music follows the player's volume alone (Alt+wheel on the result screen).");

        SongPreviewController preview(playback);
        preview.Initialize(audio);
        preview.SetVolumeScale(.6F);
        unsigned clipsBefore = clipsCreated;
        std::optional<ContinuingMusic> taken = slot.TakeMusic();
        Check(taken.has_value() && !slot.HasMusic(), "Song select takes the music from the slot.");
        preview.Adopt(std::move(*taken));
        const bool sameVoice = playback.PlaybackCount() == 1 && clipsCreated == clipsBefore;
        Check(preview.CurrentTrack() == "song.ogg" && preview.State().IsPlaying() && sameVoice,
              "Song select plays the same voice on, opening nothing.");
        Check(preview.State().PositionMicroseconds() == 725'000,
              "The carried position counts at the play's rate (0.35 s at 1.5x after 0.2 s).");
        Check(busVolumes.at("Music") == 1 && probe->volume == .6F,
              "The player's volume moves from the bus to the voice in the same frame.");
        static_cast<void>(preview.UpdatePreviewAudio(.1, SongPreviewController::EndBehavior::Repeat));
        Check(preview.State().PositionMicroseconds() == 875'000, "Song select counts on at the carried rate.");

        // A carried 1.5x song moved by the title's seek opens the file afresh at normal speed; so do a restart and a
        // play after a stop.
        const auto carry = [&] {
            GameplayAudioRouter played(playback);
            StartPlayedMusic(played, audio);
            std::optional<ContinuingMusic> carried = played.ReleaseMusic("song.ogg", 200'000, 1.5);
            played.Shutdown();
            Check(carried.has_value(), "Another play hands its music on.");
            preview.Adopt(std::move(*carried));
        };
        const auto reopensAtNormalSpeed = [&](const char *message, const auto &move) {
            carry();
            const unsigned opened = clipsCreated;
            move();
            const std::uint64_t from = preview.State().PositionMicroseconds();
            static_cast<void>(preview.UpdatePreviewAudio(.1, SongPreviewController::EndBehavior::Repeat));
            Check(clipsCreated == opened + 1 && preview.State().PositionMicroseconds() == from + 100'000, message);
        };
        reopensAtNormalSpeed("A seek in a carried song reopens it at normal speed.", [&] { preview.Seek(300'000); });
        reopensAtNormalSpeed("A restart of a carried song reopens it at normal speed.", [&] { preview.RestartTrack(); });
        reopensAtNormalSpeed("A play after a stop of a carried song reopens it at normal speed.", [&] {
            preview.Stop();
            preview.Play();
        });
        carry();
        clipsBefore = clipsCreated;

        // Its end: a second's pause, then the song from its start position at normal speed, from a new clip.
        auto next = std::make_shared<ClipProbe>();
        nextClip = next;
        probe->playing = false;
        playback.Update();
        static_cast<void>(preview.UpdatePreviewAudio(.02, SongPreviewController::EndBehavior::Repeat));
        Check(playback.PlaybackCount() == 0 && clipsCreated == clipsBefore, "At its end the carried song stops.");
        double paused = 0;
        while (clipsCreated == clipsBefore && paused < 2)
        {
            static_cast<void>(preview.UpdatePreviewAudio(.02, SongPreviewController::EndBehavior::Repeat));
            paused += .02;
        }
        constexpr double Pause = SongPreviewController::RepeatPauseSeconds;
        Check(paused >= Pause - .021 && paused <= Pause + .021,
              "The repeat waits a second after the end.");
        Check(preview.State().IsPlaying() && preview.State().PositionMicroseconds() == 0,
              "The repeat plays the song from its start position.");
        static_cast<void>(preview.UpdatePreviewAudio(.1, SongPreviewController::EndBehavior::Repeat));
        Check(preview.State().PositionMicroseconds() == 100'000, "The repeat counts at normal speed.");

        // The title during the pause: it takes the end as it is (steps to its next song) instead of repeating.
        next->playing = false;
        playback.Update();
        static_cast<void>(preview.UpdatePreviewAudio(.02, SongPreviewController::EndBehavior::Repeat));
        Check(preview.State().Transport() == MusicTransport::Stopped,
              "While it waits to repeat, the song shows as stopped.");
        const unsigned waiting = clipsCreated;
        Check(preview.UpdatePreviewAudio(.02, SongPreviewController::EndBehavior::Report) && clipsCreated == waiting,
              "The title during the pause reports the end and does not repeat.");
        preview.Shutdown();
        playback.Update();
        Check(playback.PlaybackCount() == 0, "Song select's shutdown leaves no voice.");
        audio.Shutdown();
    }

    // No music to carry: a router without a music voice gives none, and music the slot drops stops.
    void TestMusicHandoffEnds()
    {
        busVolumes.clear();
        effectStates.clear();
        auto probe = std::make_shared<ClipProbe>();
        nextClip = probe;
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, &CreateBusBackend, &CreateClip), error), error.c_str());
        AudioPlaybackManager playback;
        {
            GameplayAudioRouter silent(playback);
            error = silent.Initialize(audio).value_or(std::string{});
            Check(error.empty(), error.c_str());
            Check(!silent.ReleaseMusic("song.ogg", 0, 1), "A play without music carries nothing.");
            silent.Shutdown();
        }
        PlayResultSlot slot;
        {
            GameplayAudioRouter router(playback);
            StartPlayedMusic(router, audio);
            slot.PutMusic(router.ReleaseMusic("song.ogg", 200'000, 1));
            router.Shutdown();
        }
        Check(slot.HasMusic() && playback.PlaybackCount() == 1, "The slot keeps the music after the play.");
        slot.StopMusic();
        playback.Update();
        Check(!slot.HasMusic() && playback.PlaybackCount() == 0 && !probe->playing,
              "A retry (or the game's shutdown) stops the kept music.");

        // Music that plays out during the result screen is let go; song select then has nothing to take.
        {
            GameplayAudioRouter router(playback);
            StartPlayedMusic(router, audio);
            slot.PutMusic(router.ReleaseMusic("song.ogg", 200'000, 1));
            router.Shutdown();
        }
        probe->playing = false;
        playback.Update();
        slot.UpdateMusic(.02, 1);
        Check(!slot.HasMusic() && !slot.TakeMusic(), "Music that played out is let go.");

        // An effect the chart set up and reset (bypassed) is already the original sound: the ease leaves it alone.
        {
            effectStates.clear();
            GameplayAudioRouter router(playback);
            StartPlayedMusic(router, audio);
            router.ResetAutomation();
            const EffectState reset = effectStates.at(AudioEffectType::LowPass);
            slot.PutMusic(router.ReleaseMusic("song.ogg", 200'000, 1));
            router.Shutdown();
            slot.UpdateMusic(.35, 1);
            const EffectState after = effectStates.at(AudioEffectType::LowPass);
            Check(reset.bypassed && after.bypassed && after.value == reset.value,
                  "A bypassed effect stays bypassed and unchanged through the ease.");
            slot.StopMusic();
        }

        // Short stress: two hundred plays hand their music on and song select takes or drops it.
        const int busesBefore = liveBuses;
        SongPreviewController preview(playback);
        preview.Initialize(audio);
        for (int round = 0; round < 200; ++round)
        {
            probe = std::make_shared<ClipProbe>();
            nextClip = probe;
            GameplayAudioRouter router(playback);
            StartPlayedMusic(router, audio);
            slot.PutMusic(router.ReleaseMusic("song.ogg", 200'000, 1.25));
            router.Shutdown();
            slot.UpdateMusic(.02, 1);
            if (round % 2 == 0)
                if (std::optional<ContinuingMusic> music = slot.TakeMusic())
                    preview.Adopt(std::move(*music));
            static_cast<void>(preview.UpdatePreviewAudio(.3, SongPreviewController::EndBehavior::Repeat));
            playback.Update();
            Check(playback.PlaybackCount() <= 3, "Hand-overs never pile voices up.");
        }
        slot.StopMusic();
        preview.Shutdown();
        playback.Update();
        Check(playback.PlaybackCount() == 0, "After two hundred hand-overs no voice is left.");
        Check(liveBuses == busesBefore && liveEffects == 0, "After two hundred hand-overs no bus or effect is left.");
        audio.Shutdown();
    }

    // Song select's preview borrows the engine's audio system until its Shutdown. The engine ends the audio system
    // before the game client that owns the preview (YOUMUGame's song library), so a borrow kept past Shutdown stops a
    // checked (Debug) run when the audio system goes; this one ends first.
    void TestPreviewShutdownEndsAudioBorrow()
    {
        constexpr std::size_t Borrowing = PHANTOMCORE_CHECK_BORROWS ? 1 : 0;
        AudioPlaybackManager playback;
        SongPreviewController preview(playback);
        {
            AudioSystem audio;
            std::string error;
            Check(Done(audio.Initialize({}, &CreateBusBackend, &CreateClip), error), error.c_str());
            preview.Initialize(audio);
            Check(audio.Borrows().Count() == Borrowing, "The preview borrows the audio system once initialized.");
            preview.Shutdown();
            Check(audio.Borrows().Count() == 0, "Shutdown lets the audio system go.");
            audio.Shutdown();
        }
        // The audio system is gone, as after the engine's Run; the preview is destroyed later with nothing to stop.
        Check(!preview.State().IsPlaying(), "The preview plays nothing after Shutdown.");
    }

    void TestRetirement(StopBehavior behavior)
    {
        const auto probe = std::make_shared<ClipProbe>();
        probe->stop = behavior;
        nextClip = probe;
        AudioSystem audio;
        AudioConfig config;
        config.preferredBackend = AudioOutputBackend::NoSound;
        std::string error;
        const bool initialized = Done(audio.Initialize(config, TestAudioMiddleware().backend, &CreateClip), error);
        Check(initialized, error.c_str());
        AudioPlaybackManager playback;
        GameplayAudioRouter router(playback);
        error = router.Initialize(audio).value_or(std::string{});
        const bool routerReady = error.empty();
        Check(routerReady, error.c_str());
        const std::array<SoundId, 2> aliases{"Alias.Left", "Alias.Right"};
        error = router.RegisterSoundAliases(aliases, "fake-clip.wav").value_or(std::string{});
        const bool registered = error.empty();
        Check(registered, error.c_str());
        InternedNameTable names; // The test's own cue names; the router finds them by text.
        const std::array cues{AudioCueRequest{names.Intern("Alias.Left"), names.Intern("HitSound")}};
        router.PlayNow(cues);
        Check(playback.PlaybackCount() == 1, "The aliased clip must have one managed voice.");

        // Simulate an unfinished source operation when the Scene releases its aliases.
        probe->state = AudioClipLoadState::Loading;
        router.Shutdown();
        Check(playback.PlaybackCount() == (behavior == StopBehavior::Succeed ? 0U : 1U),
            "A failed stop must keep the voice owned by its manager.");
        probe->playing = false;
        playback.Update();
        Check(playback.PlaybackCount() == 0, "Ended voices must be collected.");
        audio.Update();
        Check(probe->destroyed == 0,
            "A pending clip must remain retired after the final voice releases it.");
        probe->state = AudioClipLoadState::Ready;
        audio.Update();
        Check(probe->destroyed == 1,
            "The retired aliased clip must release exactly once after preparation finishes.");
        audio.Shutdown();
        nextClip.reset();
    }
}

// The router's counts tell how each cue ended: a new voice, a restart of the playing sample, a restart skipped in the
// same mixer period (PERF-01), an unregistered sound. Two sound ids of one file share the voice.
void TestCueCounts()
{
    const auto probe = std::make_shared<ClipProbe>();
    nextClip = probe;
    mixerClock = 100;
    AudioSystem audio;
    std::string error;
    Check(Done(audio.Initialize({}, &CreateBusBackend, &CreateClip), error), error.c_str());
    AudioPlaybackManager playback;
    GameplayAudioRouter router(playback);
    error = router.Initialize(audio).value_or(std::string{});
    Check(error.empty(), error.c_str());
    const std::array<SoundId, 2> aliases{"Hit.Note", "Hit.Free"};
    error = router.RegisterSoundAliases(aliases, "don.wav").value_or(std::string{});
    Check(error.empty(), error.c_str());
    InternedNameTable names; // The test's own cue names; the router finds them by text.
    const auto play = [&](const char *const sound)
    {
        const std::array cue{AudioCueRequest{names.Intern(sound), names.Intern("HitSound")}};
        router.PlayNow(cue);
    };
    using Counts = GameplayAudioRouter::CueCounts;
    const auto same = [&](const Counts expected) {
        const Counts &counts = router.Counts();
        const bool voices = counts.requested == expected.requested && counts.newVoices == expected.newVoices &&
                            counts.restarts == expected.restarts;
        const bool lost = counts.unregistered == expected.unregistered && counts.failed == expected.failed;
        return voices && lost && counts.sameMixSkips == expected.sameMixSkips;
    };
    play("Hit.Note");
    Check(same({1, 1, 0, 0, 0, 0}), "The first cue starts a new voice.");
    play("Hit.Free");
    Check(same({2, 1, 0, 1, 0, 0}), "The same file again in the same mixer period is skipped (it would sound the same).");
    mixerClock = 200;
    play("Hit.Free");
    Check(same({3, 1, 1, 1, 0, 0}), "In the next mixer period the playing sample starts over.");
    play("Missing");
    Check(same({4, 1, 1, 1, 1, 0}), "A sound id with no clip counts as unregistered.");
    probe->playing = false;
    mixerClock = 300;
    play("Hit.Note");
    Check(same({5, 2, 1, 1, 1, 0}), "A sample that ended starts on a new voice.");
    // A cue named by another table (the metronome's, the next attempt's) is found by its text the same way.
    {
        InternedNameTable other;
        mixerClock = 400;
        const std::array cue{AudioCueRequest{other.Intern("Hit.Note"), other.Intern("HitSound")}};
        router.PlayNow(cue);
        Check(router.Counts().requested == 6 && router.Counts().unregistered == 1,
              "A cue named by another table finds its clip by text.");
    }
    Check(!router.Initialize(audio) && same({}), "A new session starts its counts at 0.");
    router.Shutdown();
    audio.Shutdown();
    mixerClock = 0;
    nextClip.reset();
}

// One voice of a scheduled sound, as the engine was asked for it.
struct TimedStart
{
    std::string file;
    std::optional<std::uint64_t> clock;
    float volume{};
    bool playing{true};
};
std::vector<std::shared_ptr<TimedStart>> timedStarts;
class TimedVoice final : public TestAudioVoice
{
public:
    explicit TimedVoice(std::shared_ptr<TimedStart> start) : start_(std::move(start)) {}
    bool IsPlaying() const noexcept override { return start_->playing; }
    std::optional<std::string> Stop() override
    {
        start_->playing = false;
        return std::nullopt;
    }
    std::optional<std::string> SetVolume(const float volume) override
    {
        start_->volume = volume;
        return std::nullopt;
    }

private:
    std::shared_ptr<TimedStart> start_; // Shared with timedStarts, which the test reads.
};
class TimedClip final : public TestAudioClip
{
public:
    explicit TimedClip(std::string file) : TestAudioClip(1'000'000), file_(std::move(file)) {}
    std::variant<std::unique_ptr<IAudioVoiceBackend>, std::string> Play(const AudioPlaybackSettings &settings,
                                                                        IAudioBusBackend *) override
    {
        timedStarts.push_back(std::make_shared<TimedStart>(TimedStart{file_, settings.startDspClock, settings.volume}));
        return std::make_unique<TimedVoice>(timedStarts.back());
    }

private:
    std::string file_;
};
std::variant<std::unique_ptr<IAudioClipBackend>, std::string> CreateTimedClip(IAudioBackend &,
                                                                              const std::filesystem::path &path,
                                                                              AudioLoadMode)
{
    return std::make_unique<TimedClip>(path.filename().string());
}

// Scheduled sounds (a recorded play's hits, the metronome): each starts at its own time on the mixer's clock.
class ScheduleFixture final
{
public:
    static constexpr std::uint64_t Anchor = 10'000;
    static constexpr std::uint64_t FramesPerMillisecond = TestAudioBackend::SampleRateHz / 1000;
    ScheduleFixture()
    {
        timedStarts.clear();
        busVolumes.clear();
        mixerClock = Anchor;
        std::string error;
        Check(Done(audio_.Initialize({}, &CreateBusBackend, &CreateTimedClip), error), error.c_str());
        router.emplace(playback);
        error = router->Initialize(audio_).value_or(std::string{});
        Check(error.empty(), error.c_str());
        for (const char *const file : {"don", "big"})
            Check(!router->RegisterSound(file, std::string(file) + ".wav", AudioLoadMode::Sample), "The hits load.");
        Check(!router->RegisterSound("Gameplay.Metronome.Beat", "beat.wav", AudioLoadMode::Sample, false), "The beat loads.");
        timer.Start(0, 10'000'000);
        timer.AnchorDspClock({}, Anchor, TestAudioBackend::SampleRateHz);
    }
    ~ScheduleFixture()
    {
        router.reset();
        audio_.Shutdown();
        mixerClock = 0;
    }
    ScheduleFixture(const ScheduleFixture &) = delete;
    ScheduleFixture &operator=(const ScheduleFixture &) = delete;

    void Schedule(const char *const sound, const RhythmTime at, const std::span<const AutomationValue> automation = {},
                  const char *const bus = "HitSound")
    {
        const std::array cue{AudioCueRequest{.sound = names_.Intern(sound), .bus = names_.Intern(bus), .timelineTime = at}};
        router->Schedule(cue, timer, automation);
    }
    // The mixer has mixed up to chart time `at`.
    void MixTo(const RhythmTime at)
    {
        mixerClock = ClockAt(at);
        router->Update();
        playback.Update();
    }
    [[nodiscard]] static std::uint64_t ClockAt(const RhythmTime at)
    {
        return Anchor + static_cast<std::uint64_t>(at.count()) * FramesPerMillisecond / 1000;
    }

    AudioPlaybackManager playback;
    std::optional<GameplayAudioRouter> router;
    RhythmTimer timer;

private:
    AudioSystem audio_;
    InternedNameTable names_;
};

void TestScheduledStarts()
{
    ScheduleFixture play;
    for (const int milliseconds : {100, 200, 300, 400})
        play.Schedule("don", RhythmTime{milliseconds * 1000});
    Check(timedStarts.size() == 4, "Every waiting start of one sound has a voice of its own.");
    for (std::size_t index = 0; index < timedStarts.size(); ++index)
        Check(timedStarts[index]->clock == ScheduleFixture::ClockAt(RhythmTime{100'000 * (static_cast<int>(index) + 1)}),
              "A sound starts at its time to the sample.");
    // The newest two starts that sound keep their tails; one that only waits cuts nothing.
    play.MixTo(RhythmTime{250'000});
    Check(timedStarts[0]->playing && timedStarts[1]->playing, "A start that waits does not cut an earlier tail.");
    play.MixTo(RhythmTime{300'000});
    const bool othersPlay = std::all_of(timedStarts.begin() + 1, timedStarts.end(), [](const auto &start) { return start->playing; });
    Check(!timedStarts[0]->playing && othersPlay,
          "The third start takes the first one's channel when it begins.");

    // One already mixed plays at once; another sound at one time plays beside it; the same one is heard once.
    timedStarts.clear();
    play.Schedule("big", RhythmTime{290'000});
    Check(timedStarts.size() == 1 && !timedStarts[0]->clock, "A sound whose time was mixed starts at once.");
    play.Schedule("big", RhythmTime{500'000});
    play.Schedule("don", RhythmTime{500'000});
    play.Schedule("don", RhythmTime{500'000});
    Check(timedStarts.size() == 3 && timedStarts[1]->clock == timedStarts[2]->clock,
          "Two hands at one time: both files sound, the same file once.");
    // The metronome's beats are not cut and not merged, as before.
    timedStarts.clear();
    for (const int milliseconds : {600, 601, 602, 603})
        play.Schedule("Gameplay.Metronome.Beat", RhythmTime{milliseconds * 1000}, {}, "UI");
    play.MixTo(RhythmTime{700'000});
    Check(timedStarts.size() == 4 && std::ranges::all_of(timedStarts, &TimedStart::playing), "Beats keep sounding together.");
}

// The densest Buzz (TickDivision 1024 at 120 BPM, a tick every 1.95 ms): starts closer than 5 ms become one, the same
// ones whatever the frames are, and no waiting start is lost.
void TestScheduledDenseTicks()
{
    constexpr int Ticks = 1024;
    constexpr double TickMicroseconds = 2'000'000.0 / Ticks;
    std::optional<std::vector<std::uint64_t>> first;
    for (const int perFrame : {1, 7, 250})
    {
        ScheduleFixture play;
        for (int tick = 0; tick < Ticks; ++tick)
        {
            const RhythmTime at{100'000 + static_cast<std::int64_t>(tick * TickMicroseconds)};
            play.Schedule("don", at, {}, "TickSound");
            if (tick % perFrame == 0 && at > RhythmTime{500'000})
                play.MixTo(at - RhythmDuration{500'000});
        }
        std::vector<std::uint64_t> clocks;
        for (const auto &start : timedStarts)
            clocks.push_back(start->clock.value_or(0));
        for (std::size_t index = 1; index < clocks.size(); ++index)
            Check(clocks[index] - clocks[index - 1] >= 5 * ScheduleFixture::FramesPerMillisecond &&
                      clocks[index] - clocks[index - 1] < 8 * ScheduleFixture::FramesPerMillisecond,
                  "Ticks closer than 5 ms are heard as one, and the next one after it sounds.");
        const auto &counts = play.router->Counts();
        Check(counts.requested == Ticks && counts.newVoices + counts.sameMixSkips == Ticks, "Every tick is accounted for.");
        Check(!first || *first == clocks, "The frames do not change which ticks sound.");
        first = clocks;
        Check(play.playback.PlaybackCount() < 256, "Half a second of the densest ticks fits the engine's voices.");
    }
}

// A move of the clock takes back what was not heard yet and nothing else, again and again without leaving voices.
void TestScheduledCancel()
{
    ScheduleFixture play;
    for (const int milliseconds : {100, 200, 300})
        play.Schedule("don", RhythmTime{milliseconds * 1000});
    play.MixTo(RhythmTime{200'000});
    Check(play.router->CancelPending() == ScheduleFixture::ClockAt(RhythmTime{200'000}), "It tells where the mixer is.");
    Check(timedStarts[0]->playing && timedStarts[1]->playing && !timedStarts[2]->playing,
          "What the mixer has begun goes on; what waited is silent.");
    // The same time again: its cancelled start does not swallow it.
    play.Schedule("don", RhythmTime{300'000});
    Check(timedStarts.size() == 4 && timedStarts[3]->playing, "A cancelled sound can be scheduled again at its time.");
    play.router->PauseMusicAndStopSamples();
    Check(std::ranges::none_of(timedStarts, &TimedStart::playing) && play.playback.PlaybackCount() == 0,
          "A stop silences what sounds and what waits.");
    for (int round = 0; round < 2'000; ++round)
    {
        for (int hit = 0; hit < 8; ++hit)
            play.Schedule(hit % 2 == 0 ? "don" : "big", RhythmTime{300'000 + hit * 20'000});
        if (round % 3 == 0)
            play.router->PauseMusicAndStopSamples();
        else
            static_cast<void>(play.router->CancelPending());
    }
    Check(play.playback.PlaybackCount() == 0, "Thousands of moves leave no voice behind.");
}

// #Volume of a play whose sounds are scheduled: a sound starts with the volume of its own time, and one that already
// sounds follows the changes after it. The bus keeps the player's volume alone, so nothing is counted twice.
void TestScheduledVolumes()
{
    ScheduleFixture play;
    play.router->SetVolumeOnVoices(true);
    play.router->SetVolumes(1, .5F);
    const auto volume = [](const double value) { return std::array{AutomationValue{EffectCommandType::BusVolume, "HitSound", value}}; };
    play.Schedule("don", RhythmTime{100'000}, volume(1));
    play.Schedule("don", RhythmTime{200'000}, volume(.25));
    play.Schedule("big", RhythmTime{200'000}, volume(.25), "TickSound");
    Check(timedStarts[0]->volume == 1 && timedStarts[1]->volume == .25F, "Each start has the volume of its own time.");
    Check(timedStarts[2]->volume == 1, "Another bus's volume does not reach it.");
    play.router->ApplyAutomation(volume(1), RhythmTime{150'000});
    Check(timedStarts[1]->volume == .25F, "A volume of now does not change a sound that comes later.");
    play.router->ApplyAutomation(volume(.25), RhythmTime{200'000});
    Check(timedStarts[0]->volume == .25F && timedStarts[1]->volume == .25F, "The tail follows the change.");
    Check(busVolumes.at("HitSound") == .5F, "The bus has the player's volume only.");
    play.router->SetVolumes(1, 1);
    Check(busVolumes.at("HitSound") == 1 && timedStarts[1]->volume == .25F, "Alt+wheel reaches the bus as before.");
}

// Risk report item 8: a song still decoding when the play ends is cancelled, not decoded to the end for nothing.
void TestCancelUnusedLoad()
{
    const auto probe = std::make_shared<ClipProbe>();
    probe->state = AudioClipLoadState::Loading;
    probe->playing = false;
    nextClip = probe;
    AudioSystem audio;
    AudioConfig config;
    config.preferredBackend = AudioOutputBackend::NoSound;
    std::string error;
    Check(Done(audio.Initialize(config, TestAudioMiddleware().backend, &CreateClip), error), error.c_str());
    AudioPlaybackManager playback;
    GameplayAudioRouter router(playback);
    error = router.Initialize(audio).value_or(std::string{});
    Check(error.empty(), error.c_str());
    const std::array<SoundId, 1> music{"Music"};
    error = router.RegisterSoundAliases(music, "song.mp3").value_or(std::string{});
    Check(error.empty(), error.c_str());
    router.Shutdown();
    Check(probe->cancelled == 1, "Leaving the play cancels the loading only the router held.");
    probe->state = std::string("cancelled");
    audio.Update();
    Check(probe->destroyed == 1, "The cancelled clip is released once its worker stopped.");
    audio.Shutdown();
    nextClip.reset();
}

int main()
{
    ReportTestFailuresWithoutWindows();
    unsigned failures{};
    try
    {
        TestLoadFailureWithoutMessage();
        TestUserVolumes();
        TestFollowedVolumeSteps();
        TestRegisteringAgainKeepsVolumes();
        std::cout << "PASS player volumes\n";
        TestMusicHandoff();
        TestMusicHandoffEnds();
        TestPreviewShutdownEndsAudioBorrow();
        std::cout << "PASS music hand-over\n";
    }
    catch (const std::exception& error)
    {
        ++failures;
        std::cerr << "FAIL player volumes: " << error.what() << '\n';
    }
    try
    {
        TestCueCounts();
        std::cout << "PASS cue counts\n";
    }
    catch (const std::exception& error)
    {
        ++failures;
        std::cerr << "FAIL cue counts: " << error.what() << '\n';
    }
    try
    {
        TestScheduledStarts();
        TestScheduledDenseTicks();
        TestScheduledCancel();
        TestScheduledVolumes();
        std::cout << "PASS scheduled sounds\n";
    }
    catch (const std::exception& error)
    {
        ++failures;
        std::cerr << "FAIL scheduled sounds: " << error.what() << '\n';
    }
    try
    {
        TestCancelUnusedLoad();
        std::cout << "PASS cancel unused load\n";
    }
    catch (const std::exception& error)
    {
        ++failures;
        std::cerr << "FAIL cancel unused load: " << error.what() << '\n';
    }
    for (const auto behavior : {StopBehavior::Succeed, StopBehavior::Fail})
    {
        try
        {
            TestRetirement(behavior);
            std::cout << "PASS stop behavior " << static_cast<int>(behavior) << '\n';
        }
        catch (const std::exception& error)
        {
            ++failures;
            std::cerr << "FAIL stop behavior " << static_cast<int>(behavior) << ": " << error.what() << '\n';
        }
    }
    return failures == 0 ? 0 : 1;
}

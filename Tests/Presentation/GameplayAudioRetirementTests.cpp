#include "Audio/GameplayAudioRouter.h"
#include "PhantomCore.h"
#include "Presentation/VolumeOverlay.h"
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>

using namespace PhantomCore;

namespace
{
    enum class StopBehavior { Succeed, Fail, Throw };
    struct ClipProbe
    {
        StopBehavior stop{};
        AudioClipStatus state{AudioClipLoadState::Ready};
        bool playing{true};
        unsigned destroyed{};
        unsigned cancelled{};
    };
    std::shared_ptr<ClipProbe> nextClip;

    void Check(bool value, const char* message)
    {
        if (!value) throw std::runtime_error(message);
    }

    class ProbeVoice final : public IAudioVoiceBackend
    {
    public:
        explicit ProbeVoice(std::shared_ptr<ClipProbe> probe) : probe_(std::move(probe)) {}
        bool IsPlaying() const noexcept override { return probe_->playing; }
        bool Restart(const AudioPlaybackSettings&, IAudioBusBackend*, std::string& error) override
        { probe_->playing = true; error.clear(); return true; }
        bool Stop(std::string& error) override
        {
            if (probe_->stop == StopBehavior::Throw)
                throw std::runtime_error("Injected stop exception");
            if (probe_->stop == StopBehavior::Fail)
            { error = "Injected stop failure"; return false; }
            probe_->playing = false;
            error.clear();
            return true;
        }
        bool SetPaused(bool, std::string& error) override { error.clear(); return true; }
        bool SetVolume(float, std::string& error) override { error.clear(); return true; }
        bool SetPitch(float, std::string& error) override { error.clear(); return true; }
        bool SetDelay(std::uint64_t, std::optional<std::uint64_t>, std::string& error) override
        { error.clear(); return true; }
    private:
        std::shared_ptr<ClipProbe> probe_;
    };

    class ProbeClip final : public IAudioClipBackend
    {
    public:
        explicit ProbeClip(std::shared_ptr<ClipProbe> probe) : probe_(std::move(probe)) {}
        ~ProbeClip() override { ++probe_->destroyed; }
        std::optional<std::uint64_t> GetDurationMicroseconds(std::string& error) const override
        { error.clear(); return 1'000'000; }
        AudioClipStatus Poll() override
        { return probe_->state; }
        std::unique_ptr<IAudioVoiceBackend> Play(
            const AudioPlaybackSettings&, IAudioBusBackend*, std::string& error) override
        { error.clear(); return std::make_unique<ProbeVoice>(probe_); }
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

    std::unique_ptr<IAudioClipBackend> CreateClip(
        IAudioBackend&, const std::filesystem::path&, AudioLoadMode, std::string&)
    {
        return std::make_unique<ProbeClip>(nextClip);
    }

    // Bus volumes by name, as the router sets them, and the mixer clock the bus probe reports (0: unknown).
    std::map<std::string, float, std::less<>> busVolumes;
    std::uint64_t mixerClock{};
    class ProbeBus final : public IAudioBusBackend
    {
    public:
        explicit ProbeBus(std::string name) : name_(std::move(name)) {}
        std::string_view Name() const noexcept override { return name_; }
        bool SetVolume(float volume, std::string& error) override
        { busVolumes[name_] = volume; error.clear(); return true; }
        bool SetPitch(float, std::string& error) override { error.clear(); return true; }
        bool SetMuted(bool, std::string& error) override { error.clear(); return true; }
        bool AddFadePoint(std::uint64_t, float, bool, std::string& error) override { error.clear(); return true; }
        bool ClearFadePoints(std::uint64_t, std::uint64_t, std::string& error) override { error.clear(); return true; }
        std::unique_ptr<IAudioEffectBackend> AddEffect(AudioEffectType, std::string& error) override
        { error = "No effects in the bus probe."; return {}; }
    private:
        std::string name_;
    };
    class BusBackend final : public IAudioBackend
    {
    public:
        bool Initialize(const AudioConfig&, std::string& error) override { error.clear(); return true; }
        void Update() override {}
        void Shutdown() noexcept override {}
        std::string_view Name() const noexcept override { return "Bus probe"; }
        AudioOutputBackend RequestedOutput() const noexcept override { return AudioOutputBackend::NoSound; }
        AudioOutputBackend ActiveOutput() const noexcept override { return AudioOutputBackend::NoSound; }
        bool SetOutputBackend(AudioOutputBackend, std::string& error) override { error.clear(); return true; }
        int DriverCount() const noexcept override { return 0; }
        const std::vector<AudioDeviceInfo>& OutputDrivers() const noexcept override { return devices_; }
        std::optional<int> ActiveDriverIndex() const noexcept override { return std::nullopt; }
        bool SetOutputDriver(int, std::string&) override { return false; }
        std::optional<int> RequestedSampleRate() const noexcept override { return 48000; }
        int SampleRate() const noexcept override { return 48000; }
        std::uint32_t DspBufferLength() const noexcept override { return 256; }
        int DspBufferCount() const noexcept override { return 4; }
        double EstimatedDspLatencyMilliseconds() const noexcept override { return 0; }
        bool SetSampleRate(int, std::string&) override { return false; }
        bool SetDspBufferSize(std::uint32_t, int, std::string&) override { return false; }
        std::uint64_t DspClock() const noexcept override { return mixerClock; }
        std::unique_ptr<IAudioBusBackend> CreateBus(std::string_view name, IAudioBusBackend*, std::string& error) override
        { error.clear(); return std::make_unique<ProbeBus>(std::string(name)); }
    private:
        std::vector<AudioDeviceInfo> devices_;
    };
    std::unique_ptr<IAudioBackend> CreateBusBackend() { return std::make_unique<BusBackend>(); }

    // The player's music volume scales the Music bus, effects every other bus, under chart automation.
    void TestUserVolumes()
    {
        busVolumes.clear();
        AudioSystem audio;
        std::string error;
        Check(audio.Initialize({}, &CreateBusBackend, &CreateClip, error), error.c_str());
        AudioPlaybackManager playback;
        GameplayAudioRouter router(playback);
        Check(router.Initialize(audio, error), error.c_str());
        Check(busVolumes.at("Music") == 1 && busVolumes.at("HitSound") == 1, "Buses start at full volume.");
        router.SetVolumes(.5F, .25F);
        Check(busVolumes.at("Music") == .5F && busVolumes.at("HitSound") == .25F && busVolumes.at("TickSound") == .25F,
              "Music volume scales the Music bus and effects volume every other bus.");
        Check(busVolumes.at("UserInputFeedback") == .25F && busVolumes.at("UI") == .25F,
              "Music volume scales the Music bus and effects volume every other bus.");
        const std::array automation{AutomationValue{EffectCommandType::BusVolume, "HitSound", .8}};
        router.ApplyAutomation(automation);
        Check(busVolumes.at("HitSound") == .2F, "Chart volume automation multiplies the player's volume.");
        router.SetVolumes(1, .5F);
        Check(busVolumes.at("HitSound") == .4F && busVolumes.at("Music") == 1,
              "A new player volume keeps the bus's current automation value.");
        router.ResetAutomation();
        Check(busVolumes.at("HitSound") == .5F, "Resetting automation returns the bus to the player's volume.");
        Check(router.Initialize(audio, error) && busVolumes.at("Music") == 1 && busVolumes.at("TickSound") == .5F,
              "Buses created again keep the player's volume.");
        router.Shutdown();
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
        Check(audio.Initialize({}, &CreateBusBackend, &CreateClip, error), error.c_str());
        AudioPlaybackManager playback;
        GameplayAudioRouter router(playback);
        Check(router.Initialize(audio, error), error.c_str());
        AudioVolumes saved;
        const auto follow = [&](const float notches) {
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

    void TestRetirement(StopBehavior behavior)
    {
        const auto probe = std::make_shared<ClipProbe>();
        probe->stop = behavior;
        nextClip = probe;
        AudioSystem audio;
        AudioConfig config;
        config.preferredBackend = AudioOutputBackend::NoSound;
        std::string error;
        const bool initialized = audio.Initialize(config, nullptr, &CreateClip, error);
        Check(initialized, error.c_str());
        AudioPlaybackManager playback;
        GameplayAudioRouter router(playback);
        const bool routerReady = router.Initialize(audio, error);
        Check(routerReady, error.c_str());
        const std::array<SoundId, 2> aliases{"Alias.Left", "Alias.Right"};
        const bool registered = router.RegisterSoundAliases(aliases, "fake-clip.wav", error);
        Check(registered, error.c_str());
        const std::array cues{AudioCueRequest{"Alias.Left"}};
        router.PlayNow(cues);
        Check(playback.PlaybackCount() == 1, "The aliased clip must have one managed voice.");

        // Simulate an unfinished source operation when the Scene releases its aliases.
        probe->state = AudioClipLoadState::Loading;
        router.Shutdown();
        Check(playback.PlaybackCount() == (behavior == StopBehavior::Succeed ? 0U : 1U),
            "Failed or throwing stops must keep the voice owned by its manager.");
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
    Check(audio.Initialize({}, &CreateBusBackend, &CreateClip, error), error.c_str());
    AudioPlaybackManager playback;
    GameplayAudioRouter router(playback);
    Check(router.Initialize(audio, error), error.c_str());
    const std::array<SoundId, 2> aliases{"Hit.Note", "Hit.Free"};
    Check(router.RegisterSoundAliases(aliases, "don.wav", error), error.c_str());
    const auto play = [&](const char *const sound) {
        const std::array cue{AudioCueRequest{sound}};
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
    Check(router.Initialize(audio, error) && same({}), "A new session starts its counts at 0.");
    router.Shutdown();
    audio.Shutdown();
    mixerClock = 0;
    nextClip.reset();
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
    Check(audio.Initialize(config, nullptr, &CreateClip, error), error.c_str());
    AudioPlaybackManager playback;
    GameplayAudioRouter router(playback);
    Check(router.Initialize(audio, error), error.c_str());
    const std::array<SoundId, 1> music{"Music"};
    Check(router.RegisterSoundAliases(music, "song.mp3", error), error.c_str());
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
    unsigned failures{};
    try
    {
        TestUserVolumes();
        TestFollowedVolumeSteps();
        std::cout << "PASS player volumes\n";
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
        TestCancelUnusedLoad();
        std::cout << "PASS cancel unused load\n";
    }
    catch (const std::exception& error)
    {
        ++failures;
        std::cerr << "FAIL cancel unused load: " << error.what() << '\n';
    }
    for (const auto behavior : {StopBehavior::Succeed, StopBehavior::Fail, StopBehavior::Throw})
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

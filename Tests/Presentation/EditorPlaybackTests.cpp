#include "EditorPlaybackTests.h"
#include "AudioResults.h"
#include "EditorScene/Submodules/EditorPlayback.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <limits>
#include <stdexcept>
#include <thread>

using namespace PhantomCore;

namespace
{

    using Time = RhythmTime;
    void Check(bool value, const char *message)
    {
        if (!value)
            throw std::runtime_error(message);
    }
    // A transport call the test expects to succeed; its failure fails the test with the reason.
    // The warning the editor shows when the music is let go for `reason`, with playback going on without it.
    EditorMessage MusicWarning(std::string reason)
    {
        return EditorMessage::Keyed("Editor.errors.musicWarning", {EditorMessage::Literal(std::move(reason))});
    }
    void Accept(const std::optional<EditorMessage> &failed)
    {
        if (failed)
            throw std::runtime_error(std::string(failed->Describe()));
    }
    // A controllable DSP clock makes cue deadlines, pre-roll and stalled UI
    // intervals deterministic without depending on a physical audio driver.
    std::uint64_t dspClock{};
    // Clock snapshots are dspClock + snapshotOffset. A real mixer's smoothed
    // snapshot leads or trails its raw, block-stepped clock by part of a wake.
    std::int64_t snapshotOffset{};
    class ClockBackend final : public IAudioBackend
    {
      public:
        std::optional<std::string> Initialize(const AudioConfig &) override
        {
            return std::nullopt;
        }
        void Update() override
        {
        }
        void Shutdown() noexcept override
        {
        }
        std::string_view Name() const noexcept override
        {
            return "Clock probe";
        }
        AudioOutputBackend RequestedOutput() const noexcept override
        {
            return AudioOutputBackend::NoSound;
        }
        AudioOutputBackend ActiveOutput() const noexcept override
        {
            return RequestedOutput();
        }
        std::optional<std::string> SetOutputBackend(AudioOutputBackend) override
        {
            return std::string{};
        }
        int DriverCount() const noexcept override
        {
            return 0;
        }
        const std::vector<AudioDeviceInfo> &OutputDrivers() const noexcept override
        {
            return devices;
        }
        std::optional<int> ActiveDriverIndex() const noexcept override
        {
            return std::nullopt;
        }
        std::optional<std::string> SetOutputDriver(int) override
        {
            return std::string{};
        }
        std::optional<int> RequestedSampleRate() const noexcept override
        {
            return 48000;
        }
        int SampleRate() const noexcept override
        {
            return 48000;
        }
        std::uint32_t DspBufferLength() const noexcept override
        {
            return 256;
        }
        int DspBufferCount() const noexcept override
        {
            return 4;
        }
        double EstimatedDspLatencyMilliseconds() const noexcept override
        {
            return 0;
        }
        std::optional<std::string> SetSampleRate(int) override
        {
            return std::string{};
        }
        std::optional<std::string> SetDspBufferSize(std::uint32_t, int) override
        {
            return std::string{};
        }
        std::uint64_t DspClock() const noexcept override
        {
            return dspClock;
        }
        AudioMixerClockEstimate EstimateDspClock(std::int64_t) const noexcept override
        {
            return {static_cast<std::uint64_t>(static_cast<std::int64_t>(dspClock) + snapshotOffset),
                    snapshotOffset != 0};
        }
        std::variant<std::unique_ptr<IAudioBusBackend>, std::string> CreateBus(std::string_view,
                                                                               IAudioBusBackend *) override
        {
            return std::string{};
        }

      private:
        std::vector<AudioDeviceInfo> devices;
    };
    std::unique_ptr<IAudioBackend> CreateClockBackend()
    {
        return std::make_unique<ClockBackend>();
    }
    struct Probe
    {
        bool playing{true};
        bool paused{};
        std::filesystem::path path;
        AudioPlaybackSettings settings;
        std::vector<std::uint64_t> deadlines;
        std::size_t restarts{};
    };
    std::vector<std::shared_ptr<Probe>> probes;
    std::size_t loads{};
    AudioLoadMode musicMode{AudioLoadMode::StreamAsyncAccurate};
    bool failDuration{};
    // The music file opens but does not decode (Poll reports it), as a broken or unsupported file does.
    bool failMusicDecode{};
    bool failPitch{};
    std::uint64_t clockOnStop{};
    AudioClipLoadState loadState{AudioClipLoadState::Ready};
    class Voice final : public IAudioVoiceBackend
    {
      public:
        explicit Voice(std::shared_ptr<Probe> value) : probe(std::move(value))
        {
        }
        bool IsPlaying() const noexcept override
        {
            return probe->playing;
        }
        std::optional<std::string> Restart(const AudioPlaybackSettings &settings, IAudioBusBackend *) override
        {
            ++probe->restarts;
            probe->settings = settings;
            probe->deadlines.push_back(settings.startDspClock.value_or(0));
            return std::nullopt;
        }
        std::optional<std::string> Stop() override
        {
            probe->playing = false;
            if (clockOnStop)
                dspClock = clockOnStop;
            return std::nullopt;
        }
        std::optional<std::string> SetPaused(bool value) override
        {
            probe->paused = value;
            return std::nullopt;
        }
        std::optional<std::string> SetVolume(float) override
        {
            return std::nullopt;
        }
        std::optional<std::string> SetPitch(float pitch) override
        {
            if (failPitch)
            {
                return "rate probe failure";
            }
            probe->settings.pitch = pitch;
            return std::nullopt;
        }
        std::optional<std::string> SetDelay(std::uint64_t start, std::optional<std::uint64_t>) override
        {
            probe->settings.startDspClock = start;
            return std::nullopt;
        }

      private:
        std::shared_ptr<Probe> probe;
    };
    class Clip final : public IAudioClipBackend
    {
      public:
        explicit Clip(std::filesystem::path value) : path(std::move(value))
        {
        }
        AudioClipStatus Poll() override
        {
            if (failMusicDecode && path == "music")
                return std::string("music probe decode failure");
            return loadState;
        }
        std::variant<std::uint64_t, std::string> GetDurationMicroseconds() const override
        {
            if (!failDuration)
                return std::uint64_t{2'000'000};
            return "duration probe failure";
        }
        std::variant<std::unique_ptr<IAudioVoiceBackend>, std::string> Play(const AudioPlaybackSettings &settings,
                                                                            IAudioBusBackend *) override
        {
            auto probe = std::make_shared<Probe>();
            probe->path = path;
            probe->settings = settings;
            probe->paused = settings.startPaused;
            probe->deadlines.push_back(settings.startDspClock.value_or(0));
            probes.push_back(probe);
            return std::make_unique<Voice>(probe);
        }

      private:
        std::filesystem::path path;
    };
    std::variant<std::unique_ptr<IAudioClipBackend>, std::string> CreateClip(IAudioBackend &,
                                                                             const std::filesystem::path &path,
                                                                             AudioLoadMode mode)
    {
        Check((path == "music") == (mode == musicMode),
              "Music must use the chosen async loading; hit samples must be cached.");
        ++loads;
        return std::make_unique<Clip>(path);
    }
    void TestPlaybackRates()
    {
        dspClock = 0;
        probes.clear();
        loads = 0;
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, CreateClockBackend, CreateClip), error),
              "Rate probe audio initialization failed.");
        EditorPlayback playback;
        playback.Initialize(audio);
        const std::map<std::string, std::filesystem::path> files{{"Music", "music"}, {"Don", "don"}};
        const std::vector<AudioMarker> cues{{0, "Don"}, {.01, "Don"}, {1, "Don"}};
        const auto update = [&] { playback.Update(files, 1, cues, 1, Time{3'000'000}); };
        Accept(playback.Seek(Time{-100'000}));
        Accept(playback.SetRate(.5));
        Accept(playback.Toggle());
        update();
        const auto music = probes.front();
        Check(music->settings.startDspClock == 10560 && music->settings.pitch == .5F,
              "Half speed must double negative pre-roll and change the native sample rate together.");
        dspClock = 10080; // Five source milliseconds before the song starts.
        update();
        Check(playback.Position() == Time{-5'000} && probes.back()->settings.startDspClock == 10560,
              "A half-speed cue must share the delayed music deadline.");
        const auto queued = probes.back();
        Accept(playback.SetRate(2));
        Check(playback.Position() == Time{-5'000} && music->settings.startDspClock == 10200 &&
              music->settings.pitch == 2,
              "Live rate changes must keep source position, retime pre-roll and cancel only the pending cue.");
        Check(music->restarts == 0 && !queued->playing,
              "Live rate changes must keep source position, retime pre-roll and cancel only the pending cue.");
        update();
        Check(probes.back()->settings.startDspClock == 10200 && probes.back()->settings.pitch == 2 && loads == 2,
              "The cancelled cue must be rescheduled under the new rate without reloading files.");
        dspClock = 10200;
        update();
        Check(probes.back()->settings.startDspClock == 10440,
              "A ten-source-millisecond cue gap must become five real milliseconds at double speed.");
        dspClock = 10440;
        update();
        const auto audible = probes.back();
        const auto playedCount = audible->deadlines.size();
        Accept(playback.SetRate(.25));
        update();
        Check(audible->playing && audible->settings.pitch == .25F && audible->deadlines.size() == playedCount,
              "Changing rate during an audible sample must preserve its tail and never repeat its attack.");
        Check(music->restarts == 0 && playback.Position() == Time{10'000},
              "Changing rate during an audible sample must preserve its tail and never repeat its attack.");
        dspClock += 48000;
        update();
        Check(playback.Position() == Time{260'000}, "One real second must advance 250 source ms at quarter speed.");
        playback.Pause();
        Accept(playback.SetRate(1.5));
        Accept(playback.Toggle());
        update();
        update();
        Check(music->settings.startPositionMicroseconds == 260'000 && music->settings.pitch == 1.5F && loads == 2,
              "Pause/resume must preserve the selected rate and absolute source seek position.");
        const auto futureStart = music->settings.startDspClock;
        Accept(playback.SetRate(2));
        Check(playback.Position() == Time{260'000} && music->settings.startDspClock == futureStart,
              "A rate change before the initial DSP lead expires must not advance the source cursor.");
        for (const double invalid : {0.0, 2.01, std::numeric_limits<double>::infinity(),
                                     std::numeric_limits<double>::quiet_NaN()})
        {
            const bool rejected = playback.SetRate(invalid).has_value();
            Check(rejected && playback.Rate() == 2 && playback.Active(),
                  "Invalid rates must not modify the active transport.");
        }
        failPitch = true;
        const auto failure = playback.SetRate(1);
        const bool reported = failure == EditorMessage::Literal("rate probe failure");
        failPitch = false;
        Check(reported && !playback.Active() && playback.Rate() == 2,
              "A native frequency failure must stop playback and report the error without publishing a new rate.");
        playback.Shutdown();
        audio.Update();
    }

    void TestRateChangeAcrossCueDeadline()
    {
        dspClock = 0;
        probes.clear();
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, CreateClockBackend, CreateClip), error),
              "Deadline probe initialization failed.");
        EditorPlayback playback;
        playback.Initialize(audio);
        const std::map<std::string, std::filesystem::path> files{{"Music", "music"}, {"Don", "don"}};
        const std::vector<AudioMarker> cues{{0, "Don"}, {.01, "Don"}};
        const auto update = [&] { playback.Update(files, 1, cues, 1, Time{3'000'000}); };
        Accept(playback.Seek(Time{-100'000}));
        Accept(playback.Toggle());
        update();
        dspClock = 5280; // Anchor 960 + 90 ms; the zero-time hit is queued for 5760.
        update();
        Check(probes.back()->settings.startDspClock == 5760, "Deadline probe did not queue the expected hit.");
        clockOnStop = 5761; // Simulate a mixer update during native Stop.
        Accept(playback.SetRate(2));
        clockOnStop = 0;
        update();
        Check(probes.back()->settings.startDspClock == 5760,
              "A cue crossed during a native control call must not replay; queue the next ten-ms cue instead.");
        playback.Shutdown();
        audio.Update();
    }

    // The player's volume at editor entry: music for the song voice, effects for hit sounds.
    void TestPlayerVolumes()
    {
        dspClock = 0;
        probes.clear();
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, CreateClockBackend, CreateClip), error), "Volume probe initialization failed.");
        EditorPlayback playback;
        playback.Initialize(audio);
        playback.SetVolumes(.5F, .25F);
        const std::map<std::string, std::filesystem::path> files{{"Music", "music"}, {"Don", "don"}};
        const std::vector<AudioMarker> cues{{0, "Don"}};
        const auto update = [&] { playback.Update(files, 1, cues, 1, Time{3'000'000}); };
        Accept(playback.Seek(Time{-100'000}));
        Accept(playback.Toggle());
        update();
        Check(probes.front()->path == "music" && probes.front()->settings.volume == .5F,
              "The editor's song plays at the player's music volume.");
        dspClock = 5280;
        update();
        Check(probes.back()->path == "don" && probes.back()->settings.volume == .25F,
              "Editor hit sounds play at the player's effects volume.");
        playback.Shutdown();
        audio.Update();
    }

    // The player's option decides how the editor loads its music.
    void TestMusicMode()
    {
        dspClock = 0;
        probes.clear();
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, CreateClockBackend, CreateClip), error),
              "Music mode probe initialization failed.");
        const std::map<std::string, std::filesystem::path> files{{"Music", "music"}, {"Don", "don"}};
        for (const auto mode : {AudioLoadMode::StreamAsyncBuffered, AudioLoadMode::StreamAsyncAccurate})
        {
            EditorPlayback playback;
            playback.Initialize(audio);
            playback.SetMusicMode(mode);
            musicMode = mode;
            Accept(playback.Toggle());
            playback.Update(files, 1, {}, 1, Time{3'000'000});
            Check(playback.Active() && !playback.Error() && probes.back()->path == "music",
                  "Music plays the same however it is loaded.");
            playback.Shutdown();
        }
        musicMode = AudioLoadMode::StreamAsyncAccurate;
        audio.Update();
    }

    // Without a background sound the same clock plays the notes' sounds and ends where the chart does.
    void TestPlaybackWithoutMusic()
    {
        dspClock = 0;
        snapshotOffset = 0;
        probes.clear();
        loads = 0;
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, CreateClockBackend, CreateClip), error),
              "Silent-song probe initialization failed.");
        EditorPlayback playback;
        playback.Initialize(audio);
        const std::map<std::string, std::filesystem::path> files{{"Don", "don"}};
        const std::vector<AudioMarker> cues{{0, "Don"}, {.01, "Don"}, {.5, "Don"}};
        const Time chartEnd{1'000'000};
        const auto update = [&] { playback.Update(files, 1, cues, 1, chartEnd); };
        Accept(playback.Seek(Time{-100'000}));
        Accept(playback.Toggle());
        update(); // Anchored at 960.
        Check(playback.Active() && loads == 1 && !playback.MusicDuration(),
              "Playback starts without a music file and loads the hit sound alone.");
        dspClock = 5280; // 90 ms played: the zero-time hit is queued for 5760.
        update();
        Check(playback.Position() == Time{-10'000} && probes.size() == 1 &&
                  probes.back()->settings.startDspClock == 5760,
              "Hit sounds keep their chart times without music.");
        Accept(playback.SetRate(2));
        update();
        Check(playback.Position() == Time{-10'000} && probes.back()->settings.startDspClock == 5520,
              "A rate change retimes the hits of a song without music.");
        dspClock = 5280 + 2880; // 60 ms at double speed.
        update();
        Check(playback.Position() == Time{110'000}, "The cursor advances at the rate without music.");
        playback.Pause();
        const auto paused = playback.Position();
        dspClock += 48000;
        update();
        Check(!playback.Active() && playback.Position() == paused, "A pause keeps the position.");
        Accept(playback.SetRate(1));
        Accept(playback.Toggle());
        update();
        const auto resumed = dspClock + 960;
        dspClock = resumed + 18000; // 375 ms on: 485 ms, just before the half-second hit.
        update();
        Check(playback.Position() == Time{485'000} && probes.back()->settings.startDspClock == resumed + 18720,
              "Resuming continues the hit sounds from the kept position.");
        dspClock = resumed + 48000;
        update();
        Check(!playback.Active() && playback.Position() == chartEnd && !playback.Error(),
              "Playback without music stops at the chart's end.");

        // At or past the end there is nothing to play: the cursor stays where the user put it.
        for (const Time past : {chartEnd, chartEnd + Time{8'000'000}})
        {
            Accept(playback.Seek(past));
            Accept(playback.Toggle());
            update();
            Check(!playback.Active() && playback.Position() == past && !playback.Error(),
                  "Space past the end keeps the cursor and starts nothing.");
        }
        Accept(playback.Seek(Time{400'000}));
        Accept(playback.Toggle());
        update();
        Check(playback.Active(), "After a Space past the end, playing from inside works again.");

        // The same transport takes a music file that appears later, and loses one that goes away.
        playback.Pause();
        const std::map<std::string, std::filesystem::path> withMusic{{"Music", "music"}, {"Don", "don"}};
        Accept(playback.Seek(Time{}));
        Accept(playback.Toggle());
        playback.Update(withMusic, 2, cues, 1, chartEnd);
        Check(playback.Active() && playback.MusicDuration() == Time{2'000'000},
              "A background sound added later plays and sets its own length.");
        playback.Pause();
        Accept(playback.Toggle());
        playback.Update(files, 3, cues, 1, chartEnd);
        Check(playback.Active() && !playback.MusicDuration() && !playback.Error(),
              "A background sound removed later leaves the hit sounds playing.");
        playback.Shutdown();
        audio.Update();
    }

    // A Music file that does not decode is like none (FMT-01): the hit sounds play on the same clock, the end is the
    // chart's, and MusicWarning says why. New files try the music again.
    void TestPlaybackWithUnreadableMusic()
    {
        dspClock = 0;
        snapshotOffset = 0;
        probes.clear();
        loads = 0;
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, CreateClockBackend, CreateClip), error),
              "Unreadable-music probe initialization failed.");
        EditorPlayback playback;
        playback.Initialize(audio);
        const std::map<std::string, std::filesystem::path> files{{"Music", "music"}, {"Don", "don"}};
        const std::vector<AudioMarker> cues{{0, "Don"}, {.5, "Don"}};
        const Time chartEnd{1'000'000};
        failMusicDecode = true;
        Accept(playback.Seek(Time{-100'000}));
        Accept(playback.Toggle());
        playback.Update(files, 1, cues, 1, chartEnd);
        Check(playback.Active() && !playback.Error() && !playback.MusicDuration(),
              "Music that does not decode leaves playback running without it.");
        Check(playback.MusicWarning() == MusicWarning("music probe decode failure"),
              "The music warning says why the music did not decode.");
        Check(playback.DroppedMusicOf(1) && !playback.DroppedMusicOf(2),
              "The dropped music belongs to the files it was read from, not to the next ones.");
        dspClock = 5280; // 90 ms played: the zero-time hit is queued for 5760.
        playback.Update(files, 1, cues, 1, chartEnd);
        Check(probes.size() == 1 && probes.back()->path == "don" && probes.back()->settings.startDspClock == 5760,
              "The hit sounds play at their chart times without the music.");
        dspClock = 5280 + 96000;
        playback.Update(files, 1, cues, 1, chartEnd);
        Check(!playback.Active() && playback.Position() == chartEnd && !playback.Error(),
              "Without its music playback stops at the chart's end.");

        // New files read the music again; once it decodes it plays and the warning is gone.
        failMusicDecode = false;
        Accept(playback.Seek(Time{}));
        Accept(playback.Toggle());
        playback.Update(files, 2, cues, 1, chartEnd);
        Check(playback.Active() && !playback.MusicWarning() && playback.MusicDuration() == Time{2'000'000},
              "Music that decodes again plays and clears the warning.");
        playback.Shutdown();
        audio.Update();
    }

    // The anchor and the cursor share the clock snapshot; whether a queued hit
    // was mixed is read from the raw clock, which the snapshot can trail or lead.
    void TestSnapshotAndMixerClocks()
    {
        dspClock = 0;
        snapshotOffset = 0;
        probes.clear();
        AudioSystem audio;
        std::string error;
        Check(Done(audio.Initialize({}, CreateClockBackend, CreateClip), error),
              "Snapshot probe initialization failed.");
        const std::map<std::string, std::filesystem::path> files{{"Music", "music"}, {"Don", "don"}};
        {
            EditorPlayback playback;
            playback.Initialize(audio);
            const std::vector<AudioMarker> cues{{0, "Don"}, {.5, "Don"}};
            const auto update = [&] { playback.Update(files, 1, cues, 1, Time{3'000'000}); };
            Accept(playback.Toggle());
            update(); // Anchored at 960.
            dspClock = 24960; // The mixer reached the half-second hit; the snapshot trails by 5 ms.
            snapshotOffset = -240;
            update();
            const auto hit = probes.back();
            Check(playback.Position() == Time{495'000} && hit->settings.startDspClock == 24960,
                  "The cursor must be read from the clock snapshot that anchored it.");
            const auto deadlines = hit->deadlines.size();
            Accept(playback.SetRate(2));
            Check(playback.Position() == Time{495'000} && hit->playing && hit->settings.pitch == 2,
                  "A rate change must keep the cursor and only retune a hit the mixer already reached.");
            Check(hit->deadlines.size() == deadlines,
                  "A rate change must keep the cursor and only retune a hit the mixer already reached.");
            dspClock += 48000;
            update();
            Check(playback.Position() == Time{2'495'000},
                  "After a rate change the cursor must advance from the re-anchored snapshot.");
            playback.Shutdown();
        }
        dspClock = 0;
        snapshotOffset = 0;
        probes.clear();
        {
            EditorPlayback playback;
            playback.Initialize(audio);
            const std::vector<AudioMarker> cues{{0, "Don"}, {.01, "Don"}};
            const auto update = [&] { playback.Update(files, 1, cues, 1, Time{3'000'000}); };
            Accept(playback.Seek(Time{-100'000}));
            Accept(playback.Toggle());
            update();
            dspClock = 5280;
            update();
            const auto queued = probes.back();
            Check(queued->settings.startDspClock == 5760, "Snapshot probe did not queue the expected hit.");
            snapshotOffset = 600; // The snapshot is past the hit's deadline; the mixer is not.
            Accept(playback.SetRate(2));
            Check(!queued->playing && playback.Position() == Time{2'500},
                  "A hit the mixer has not reached must be cancelled for re-queueing, not only retuned.");
            update();
            Check(probes.back() != queued && probes.back()->settings.startDspClock == 5820 &&
                      probes.back()->settings.pitch == 2,
                  "The cancelled hit must be queued once under the new rate mapping.");
            playback.Shutdown();
        }
        snapshotOffset = 0;
        audio.Update();
    }
} // namespace

void TestEditorPlayback()
{
    TestPlaybackRates();
    TestPlayerVolumes();
    TestRateChangeAcrossCueDeadline();
    TestSnapshotAndMixerClocks();
    TestPlaybackWithoutMusic();
    TestPlaybackWithUnreadableMusic();
    TestMusicMode();
    dspClock = 0;
    probes.clear();
    loads = 0;
    AudioSystem audio;
    std::string error;
    Check(Done(audio.Initialize({}, CreateClockBackend, CreateClip), error), "Probe audio initialization failed.");
    EditorPlayback playback;
    playback.Initialize(audio);
    const std::map<std::string, std::filesystem::path> files{{"Music", "music"}, {"Don", "don"}, {"Alias", "don"}};
    // The second zero-time cue is the same file at the same time (a big note's two hits on one chart hit sound).
    const std::vector<AudioMarker> cues{{0, "Don"}, {0, "Alias"}, {.005, "Alias"}, {.010, "Don"}, {1, "Don"}};
    const auto update = [&] { playback.Update(files, 1, cues, 1, Time{3'000'000}); };
    Accept(playback.Toggle());
    loadState = AudioClipLoadState::Loading;
    update();
    Check(playback.Active() && probes.empty() && loads == 2,
          "Loading must not advance time or allocate a voice; aliases must share a clip.");
    Check(playback.Position() == Time{},
          "Loading must not advance time or allocate a voice; aliases must share a clip.");
    loadState = AudioClipLoadState::Ready;
    update();
    Check(probes.size() == 2 && probes[0]->settings.startDspClock == 960 && !probes[0]->paused,
          "Music and first hit must share the DSP anchor.");
    Check(probes[1]->deadlines == std::vector<std::uint64_t>{960}, "Music and first hit must share the DSP anchor.");
    const auto musicProbe = probes[0];
    for (int i = 0; i < 1000; ++i)
        update();
    Check(probes.size() == 2 && probes[1]->deadlines.size() == 1 && loads == 2,
          "Before the lead deadline, dense ticks must not overwrite the first queued hit or reload files.");
    dspClock = 960;
    update();
    dspClock = 1200;
    update();
    Check(probes[1]->deadlines == std::vector<std::uint64_t>{960, 1200, 1440},
          "Dense ticks must reuse one native voice at their exact deadlines; one file at one time starts once.");
    dspClock = 24960;
    update();
    Check(playback.Position() == Time{500'000}, "Playback time must derive from DSP samples.");
    playback.Pause();
    dspClock += 48000;
    update();
    Check(!playback.Active() && playback.Position() == Time{500'000} && musicProbe->playing,
          "Pause must retain paused music while stopping transient samples.");
    Check(musicProbe->paused && !probes[1]->playing,
          "Pause must retain paused music while stopping transient samples.");
    Accept(playback.Toggle());
    update();
    Check(probes.size() == 2 && musicProbe->settings.startPositionMicroseconds == 500'000 && loads == 2,
          "Resume must seek the same music voice without loading sources again.");
    Check(musicProbe->paused && !musicProbe->settings.startDspClock,
          "A requested source seek must remain paused without anchoring a stale DSP deadline.");
    loadState = AudioClipLoadState::Loading;
    dspClock += 48000;
    update();
    Check(playback.Active() && playback.Position() == Time{500'000} && musicProbe->paused,
          "Waiting for an async source seek must freeze the timeline and leave the prepared voice paused.");
    loadState = AudioClipLoadState::Playing;
    update();
    Check(!musicProbe->paused && musicProbe->settings.startDspClock == dspClock + 960,
          "A completed seek must anchor playback to the current DSP clock.");
    loadState = AudioClipLoadState::Ready;
    Accept(playback.Seek(Time{-100'000}));
    update();
    update();
    Check(playback.Active() && musicProbe->settings.startPositionMicroseconds == 0 &&
              musicProbe->settings.startDspClock == dspClock + 5760,
          "Negative pre-roll must schedule the song at timeline zero.");
    Accept(playback.Seek(Time{900'000}));
    update();
    update(); // The requested source seek must finish before the new DSP anchor.
    const auto anchor = dspClock + 960;
    dspClock = anchor + 48000; // A suspended UI skips a past one-second cue.
    update();
    Check(probes.size() == 2, "Returning after a stall must not burst expired hit sounds.");
    dspClock += 96000;
    update();
    Check(!playback.Active() && playback.Position() == Time{3'000'000},
          "Playback must stop at the later of music end and final long-note tail.");
    Accept(playback.Seek(Time{}));
    const bool rejected = playback.Seek(Time::min()).has_value();
    Check(rejected && playback.Position() == Time{}, "Invalid seeking must preserve the playback position.");
    Accept(playback.Toggle());
    failDuration = true;
    update();
    // Music whose length cannot be read is like no music (FMT-01): the hit sounds go on and the music only warns.
    Check(playback.Active() && !playback.Error() && !playback.MusicDuration(),
          "A music duration failure goes on without the music.");
    Check(playback.MusicWarning() == MusicWarning("duration probe failure"), "A music duration failure warns why.");
    failDuration = false;
    playback.Shutdown();
    audio.Update();
    Check(std::ranges::none_of(probes, [](const auto &probe) { return probe->playing; }),
          "Shutdown must leave no editor voice running.");
}

void TestEditorPlaybackWithFmod(const std::filesystem::path &musicPath)
{
    AudioSystem audio;
    AudioConfig config;
    config.preferredBackend = AudioOutputBackend::NoSound;
    std::string error;
    Check(Done(audio.Initialize(config, nullptr, nullptr), error), error.c_str());
    auto clip = Made(audio.LoadSound(musicPath, AudioLoadMode::StreamAsyncAccurate), error);
    if (!clip)
        throw std::runtime_error(error);
    const auto waitFor = [&](const auto &ready)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (!ready() && std::chrono::steady_clock::now() < deadline)
        {
            audio.Update();
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        Check(ready(), "Actual FMOD playback did not reach the expected state.");
    };
    waitFor([&] { return clip->Poll() == AudioClipStatus{AudioClipLoadState::Ready}; });
    const std::uint64_t duration = Value(clip->GetDurationMicroseconds(), error).value_or(0);
    Check(duration > 1'000'000, "Actual music duration missing.");
    AudioPlaybackSettings settings;
    settings.startPaused = true;
    settings.startPositionMicroseconds = duration - 100'000;
    auto voice = Made(clip->Play(settings, nullptr), error);
    if (!voice)
        throw std::runtime_error(error);
    waitFor([&] { return voice->PreparationState() == AudioPreparationStatus{AudioPreparationState::Ready}; });
    Check(Done(voice->SetDelay(audio.DspClock() + 4800, std::nullopt), error) && Done(voice->SetPaused(false), error),
          error.c_str());
    waitFor([&] { return !voice->IsPlaying(); }); // Near-end seek must end rather than play the entire song.
    voice.reset();
    waitFor([&] { return clip->Poll() == AudioClipStatus{AudioClipLoadState::Ready}; });
    settings.startPositionMicroseconds = duration - 1;
    voice = Made(clip->Play(settings, nullptr), error);
    Check(voice != nullptr, "A position one microsecond before the source end must be accepted.");
    waitFor([&] { return voice->PreparationState() == AudioPreparationStatus{AudioPreparationState::Ready}; });
    Check(Done(voice->SetPaused(false), error), error.c_str());
    waitFor([&] { return !voice->IsPlaying(); });
    voice.reset();
    waitFor([&] { return clip->Poll() == AudioClipStatus{AudioClipLoadState::Ready}; });
    settings.startPositionMicroseconds = duration + 1'000'000;
    Check(!Made(clip->Play(settings, nullptr), error) && !error.empty(),
          "FMOD must reject a position beyond the source.");
    audio.RetireClip(std::move(clip));
    audio.Update();

    EditorPlayback playback;
    playback.Initialize(audio);
    const std::map<std::string, std::filesystem::path> files{{"Music", musicPath}};
    const auto update = [&]
    {
        playback.Update(files, 1, {}, 1, Time{});
        if (playback.Error())
            throw std::runtime_error(std::string(playback.Error()->Describe()));
    };
    for (int attempt = 0; attempt < 12; ++attempt)
    {
        constexpr std::array rates{.25, .5, 1.0, 1.5, 2.0};
        Accept(playback.SetRate(rates[static_cast<std::size_t>(attempt) % rates.size()]));
        // Cover ordinary Space pause/resume and seeks made while paused.
        if (attempt % 3 == 1)
            Accept(playback.Seek(Time{1'000'000}));
        if (attempt % 3 == 2)
            Accept(playback.Seek(Time{-100'000}));
        const auto start = playback.Position();
        Accept(playback.Toggle());
        waitFor([&] { update(); return playback.Position() >= start + Time{100'000}; });
        Check(playback.Active(), "Repeated actual MP3 playback must remain active after preparing the seek.");
        const auto beforeRateChange = playback.Position();
        Accept(playback.SetRate(playback.Rate() == 2 ? .5 : 2));
        Check(playback.Active() && playback.Position() >= beforeRateChange &&
                  playback.Position() - beforeRateChange < Time{100'000},
              "Actual FMOD live rate changes must preserve position without a new source seek.");
        Accept(playback.Toggle());
        const auto paused = playback.Position();
        update();
        Check(!playback.Active() && playback.Position() == paused, "Space pause must freeze the actual music cursor.");
    }
    Accept(playback.Seek(Time{static_cast<Time::rep>(duration - 300'000)}));
    Accept(playback.Toggle());
    waitFor(
        [&]
        {
            update();
            return !playback.Active();
        });
    Check(playback.Position() == Time{static_cast<Time::rep>(duration)},
          "FMOD editor transport must stop at music end.");
    playback.Shutdown();
    audio.Update();
}

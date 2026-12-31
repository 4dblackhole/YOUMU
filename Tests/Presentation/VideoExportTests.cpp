#include <Windows.h>
#include <Psapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include "CanvasQueries.h"
#include "App/GameDataPaths.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "GameFlow/PlaySessionLoader.h"
#include "GameFlow/SongLibrary.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "GameScene/MusicSelectScene/MusicSelectScene.h"
#include "GameScene/ResultScene/ResultScene.h"
#include "Mode/Replay/AutoPlay.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include "ScopedTestFolder.h"
#include "Taiko/TaikoMode.h"
#include "TestAssets.h"
#include "../CountedSeeds.h"
#include "../SongSelectionEdits.h"
#include "../TestFailureReporting.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace PhantomCore;
using Microsoft::WRL::ComPtr;

namespace PhantomCore
{
struct InputStateTestAccess
{
    static void Begin(InputState &input) { input.BeginUpdate(); }
    static void Press(InputState &input, std::uint16_t key, std::int64_t ticks) { input.SetKey(key, true, ticks); }
    static void Release(InputState &input, std::uint16_t key, std::int64_t ticks) { input.SetKey(key, false, ticks); }
    static void Pointer(InputState &input, float x, float y)
    { input.SetMousePosition(static_cast<std::int32_t>(x), static_cast<std::int32_t>(y), true); }
    static void Button(InputState &input, bool down) { input.SetMouseButton(MouseButton::Left, down, 1); }
};
} // namespace PhantomCore

// The production result screen and song select on a hidden engine window make an MP4 of a play and of an auto play, and
// the files are read back. With
// "--sample <ymp> <music> <out.mp4> [<bg> [<width> <height>]]" it instead makes the video of a chart's auto play, for
// people to watch, and tells how the window ran meanwhile.
namespace
{
    constexpr int SoundRate = 48'000;

    void Check(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error(message);
    }
    void Require(const HRESULT result, const char *const step)
    {
        Check(SUCCEEDED(result), std::string(step) + " failed: " + std::to_string(result));
    }

    struct Video
    {
        UINT32 width{}, height{};
        std::vector<LONGLONG> times;
        // For each frame a few rows of its picture, enough to tell frames apart.
        std::vector<std::vector<BYTE>> rows;
        std::vector<float> sound;
    };

    [[nodiscard]] Video ReadVideo(const std::filesystem::path &path)
    {
        Video video;
        ComPtr<IMFAttributes> attributes;
        Require(MFCreateAttributes(&attributes, 1), "Attributes");
        Require(attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE), "Video processing");
        ComPtr<IMFSourceReader> reader;
        Require(MFCreateSourceReaderFromURL(path.c_str(), attributes.Get(), &reader), "Open the video");
        constexpr auto Pictures = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
        constexpr auto Sound = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
        const auto decode = [&](const DWORD stream, const GUID &major, const GUID &format) {
            ComPtr<IMFMediaType> type;
            Require(MFCreateMediaType(&type), "Media type");
            Require(type->SetGUID(MF_MT_MAJOR_TYPE, major), "Major type");
            Require(type->SetGUID(MF_MT_SUBTYPE, format), "Subtype");
            Require(reader->SetCurrentMediaType(stream, nullptr, type.Get()), "Decode type");
        };
        decode(Pictures, MFMediaType_Video, MFVideoFormat_RGB32);
        decode(Sound, MFMediaType_Audio, MFAudioFormat_Float);
        ComPtr<IMFMediaType> native;
        Require(reader->GetNativeMediaType(Pictures, 0, &native), "Native type");
        Require(MFGetAttributeSize(native.Get(), MF_MT_FRAME_SIZE, &video.width, &video.height), "Frame size");
        const auto each = [&](const DWORD stream, const auto &take) {
            for (;;)
            {
                DWORD flags{};
                LONGLONG time{};
                ComPtr<IMFSample> sample;
                Require(reader->ReadSample(stream, 0, nullptr, &flags, &time, &sample), "Read");
                if (sample)
                {
                    ComPtr<IMFMediaBuffer> buffer;
                    Require(sample->ConvertToContiguousBuffer(&buffer), "Buffer");
                    BYTE *data{};
                    DWORD length{};
                    Require(buffer->Lock(&data, nullptr, &length), "Lock");
                    take(time, std::span<const BYTE>(data, length));
                    static_cast<void>(buffer->Unlock());
                }
                if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
                    return;
            }
        };
        each(Pictures, [&](const LONGLONG time, const std::span<const BYTE> pixels) {
            video.times.push_back(time);
            constexpr std::size_t Rows = 24;
            const std::size_t row = static_cast<std::size_t>(video.width) * 4, step = video.height / Rows;
            std::vector<BYTE> kept;
            for (std::size_t line = 0; line < Rows; ++line)
                for (std::size_t x = 0; x < row; x += 16)
                    kept.push_back(pixels[line * step * row + x + 1]);
            video.rows.push_back(std::move(kept));
        });
        each(Sound, [&](const LONGLONG time, const std::span<const BYTE> bytes) {
            const auto start = static_cast<std::size_t>(std::llround(static_cast<double>(std::max<LONGLONG>(time, 0)) * SoundRate / 1e7));
            const std::span samples(reinterpret_cast<const float *>(bytes.data()), bytes.size() / sizeof(float));
            video.sound.resize(std::max(video.sound.size(), start + samples.size() / 2));
            for (std::size_t index = 0; index < samples.size() / 2; ++index)
                video.sound[start + index] = samples[index * 2];
        });
        return video;
    }

    [[nodiscard]] double Difference(const std::vector<BYTE> &left, const std::vector<BYTE> &right)
    {
        double sum = 0;
        for (std::size_t at = 0; at < left.size(); ++at)
            sum += std::abs(static_cast<int>(left[at]) - right[at]);
        return sum / static_cast<double>(left.size());
    }

    // How bright the rows kept of a frame are on average, 0..255.
    [[nodiscard]] double Brightness(const std::vector<BYTE> &rows)
    {
        double sum = 0;
        for (const BYTE value : rows)
            sum += value;
        return rows.empty() ? 0.0 : sum / static_cast<double>(rows.size());
    }

    // The export of a play that failed (FAIL-01.8): the video ends with the failure and its sound. out: where to keep
    // the video, for a look at it.
    struct FailedPlay
    {
        std::optional<std::filesystem::path> out;
    };

    class OtherScreen final : public GameScene
    {
      public:
        void Initialize(const EngineServices &) override {}
        void Update(const UpdateContext &, SceneManager &) override {}
        void Render(const RenderContext &) override {}
    };
    class NoFolders final : public IFolderOpener
    {
      public:
        void Open(const std::filesystem::path &) override {}
    };

    struct Sample
    {
        std::filesystem::path pattern, music, out;
        std::optional<std::filesystem::path> background;
        std::uint32_t width{1920}, height{1080};
    };

    // The process's private memory in MB, as the game's statistics count it.
    [[nodiscard]] double PrivateMemoryMb()
    {
        PROCESS_MEMORY_COUNTERS_EX counters{};
        counters.cb = sizeof(counters);
        static_cast<void>(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                                               sizeof(counters)));
        return static_cast<double>(counters.PrivateUsage) / (1024.0 * 1024.0);
    }

    class ExportClient final : public IGameClient
    {
      public:
        ExportClient(bool &verified, std::optional<Sample> sample, std::optional<FailedPlay> failed = {})
            : verified_(verified), sample_(std::move(sample)), failed_(std::move(failed))
        {
        }
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig config;
            config.showWindow = false;
            config.windowWidth = sample_ ? sample_->width : 1280;
            config.windowHeight = sample_ ? sample_->height : 720;
            if (sample_)
            {
                // A set rate, so that the window's frames a second compare between runs: a 360 Hz display drawn at
                // twice its rate.
                config.renderRateOverrideHz = 360.0;
                config.renderRateMode = RenderRateMode::DisplayDouble;
            }
            config.audio.preferredBackend = AudioOutputBackend::NoSound;
            return config;
        }
        void Initialize(const EngineServices &services) override
        {
            visuals_.Initialize(*services.visual2DRendering, WindowPixels(services));
            theme_.Refresh(skins_, visuals_);
            toasts_.Initialize(visuals_, *services.window);
            services_.emplace(services);
            GameplayLaunchRequest request;
            if (sample_)
            {
                request = {sample_->pattern, {}, sample_->music, "Taiko"};
                request.backgroundPath = sample_->background;
                request.songTitle = L"Sample";
                request.patternTitle = L"Auto play";
            }
            else if (failed_)
            {
                // Three measures of sixteenths, an eighth of a second apart: nothing is hit, so a chosen Lunatic gauge
                // runs out at the sixth.
                std::ofstream chart(Chart(), std::ios::binary);
                chart << "Version: 1\nPattern Name: Export\nMode: Taiko\nBase BPM: 120\n[Pattern]\n";
                constexpr int Measures = 3, Sixteenths = 16;
                for (int measure = 0; measure < Measures; ++measure)
                {
                    for (int note = 0; note < Sixteenths; ++note)
                        chart << note << "/" << Sixteenths << "," << (note % 3 == 2 ? 2 : 1) << ",0\n";
                    if (measure + 1 < Measures)
                        chart << "--\n";
                }
                request = {Chart(), {}, {}, "Taiko"};
                request.playOptions.hpGauge = HpGaugeKind::Lunatic;
                request.songTitle = L"Export: fixture";
                request.patternTitle = L"Oni";
            }
            else
            {
                std::ofstream(Chart(), std::ios::binary) << "Version: 1\nPattern Name: Export\nMode: Taiko\nBase BPM: 120\n"
                                                            "[Pattern]\n0/1,1,0\n1/4,2,0\n1/2,1,0\n3/4,2,0\n";
                request = {Chart(), {}, {}, "Taiko"};
                request.songTitle = L"Export: fixture";
                request.patternTitle = L"Oni";
            }
            request.volumes.master = 10; // The video must not follow the speakers' volume.
            store_.Set(request);
            if (failed_)
            {
                result_ = FailedResult();
                failedAt_ = result_->Summary().endTime;
            }
            else
                result_ = sample_ ? AutoPlay() : Play();
            Check(result_ != nullptr, "There is a play to export.");
            MakeSong();
            scenes_.Initialize(*services_);
            Check(scenes_.RegisterScene(std::string(LobbySceneId), SceneRetention::KeepAlive,
                                        [this] { return NewSongSelect(); }), "Song select");
            for (const auto id : {LogoSceneId, RhythmTestSceneId})
                Check(scenes_.RegisterScene<OtherScreen>(std::string(id), SceneRetention::KeepAlive), "Another screen");
            Check(scenes_.RegisterScene(std::string(ResultSceneId), SceneRetention::DestroyOnExit,
                                        [this] { return NewResultScene(); }), "Result");
            Check(scenes_.Start(ResultSceneId), "The result screen starts.");
        }
        bool Update(const UpdateContext &context) override
        {
            Check(context.totalSeconds < 600, "The export checks timed out in phase " + std::to_string(phase_));
            InputStateTestAccess::Begin(input_);
            InputStateTestAccess::Pointer(input_, pointer_.x, pointer_.y);
            InputStateTestAccess::Button(input_, false);
            ticks_ = context.audio.CaptureClockSnapshot().performanceCounterTicks;
            now_ = context.totalSeconds;
            longestUpdate_ = std::max(longestUpdate_, context.performance ? context.performance->longestLoopSeconds : 0.0);
            ++frames_;
            Measure();
            try
            {
                if (sample_)
                    MakeSample();
                else if (failed_)
                    ExportFailure();
                else
                    Run();
            }
            catch (const std::exception &error)
            {
                std::fprintf(stderr, "Phase %d frame %d: %s\n", phase_, frames_, error.what());
                throw;
            }
            static_cast<void>(scenes_.Update({context.deltaSeconds, context.totalSeconds, context.updateIndex, input_,
                                              context.audio, context.performance}));
            toasts_.Update(input_, context.deltaSeconds, false);
            playback_.Update();
            visuals_.Update(context.deltaSeconds);
            return !verified_;
        }
        void Render(const RenderContext &context) override
        {
            windowFrames_ += measuring_ ? 1 : 0;
            scenes_.Render(context);
            visuals_.Render(context);
        }
        void OnResize(const std::uint32_t width, const std::uint32_t height) override
        {
            visuals_.OnResize(width, height);
            scenes_.OnResize(width, height);
        }
        void Shutdown() noexcept override
        {
            scenes_.Shutdown();
            toasts_.Shutdown();
            theme_.ReleaseImages();
            visuals_.Shutdown();
            services_.reset();
        }

      private:
        // The play's clock and its hits, as Play judges them.
        static constexpr RhythmTime Start{-1'000'000}, End{2'500'000};
        static constexpr std::array<double, 4> HitSeconds{0.004, 0.495, 1.0, 1.510};

        [[nodiscard]] static Size WindowPixels(const EngineServices &services)
        {
            const auto size = services.window->ClientSize();
            return {static_cast<float>(size.width), static_cast<float>(size.height)};
        }
        [[nodiscard]] std::filesystem::path Chart() const { return folder_.Path() / "export.ymp"; }
        [[nodiscard]] std::filesystem::path Videos() const { return folder_.Path() / "Videos"; }

        [[nodiscard]] std::unique_ptr<IPlayResult> Play() const
        {
            const auto loaded = TaikoMode{}.LoadSession(Chart());
            Check(loaded.Succeeded(), "The chart loads.");
            auto &session = *loaded.session;
            PlayHp gauge = CreateSessionHp(session);
            session.SetHp(&gauge);
            session.SetResultInitialTime(Start);
            constexpr std::array<PhysicalKey, 4> Keys{'C', 'D', 'C', 'D'};
            for (std::size_t hit = 0; hit < Keys.size(); ++hit)
            {
                const RhythmTime at{std::llround(HitSeconds[hit] * 1e6)};
                static_cast<void>(session.ProcessInput(Keys[hit], InputEdge::Pressed, at));
                static_cast<void>(session.ProcessInput(Keys[hit], InputEdge::Released, at + RhythmDuration{30'000}));
            }
            static_cast<void>(session.Update(End));
            return session.TakeResult(PlayEndReason::Completed, End, {});
        }
        // The failed fixture untouched: the clock moves on in small steps until its gauge has run out.
        [[nodiscard]] std::unique_ptr<IPlayResult> FailedResult() const
        {
            PlaySessionOptions options;
            options.play.hpGauge = HpGaugeKind::Lunatic;
            const auto loaded = TaikoMode{options}.LoadSession(Chart());
            Check(loaded.Succeeded(), "The failing chart loads.");
            auto &session = *loaded.session;
            PlayHp gauge = CreateSessionHp(session);
            session.SetHp(&gauge);
            session.SetResultInitialTime(Start);
            constexpr RhythmDuration Frame{4'000};
            RhythmTime time{};
            while (!session.HpRanOut())
            {
                Check(time < End, "A chosen Lunatic gauge runs out after six misses.");
                time += Frame;
                static_cast<void>(session.Update(time));
            }
            auto result = session.TakeResult(PlayEndReason::Completed, time, {});
            Check(result->Summary().IsFailed() && result->Summary().EndedByHp(), "The fixture is a play that failed.");
            return result;
        }
        [[nodiscard]] std::unique_ptr<IPlayResult> AutoPlay() const
        {
            const TaikoMode mode;
            const auto loaded = mode.LoadSession(sample_->pattern);
            Check(loaded.Succeeded(), "The sample chart loads.");
            PlayHp gauge = CreateSessionHp(*loaded.session);
            loaded.session->SetHp(&gauge);
            auto run = RunAutoPlay(mode, *loaded.session, RhythmTime{-2'000'000});
            Check(run.has_value(), "The mode plays the sample.");
            return std::move(run->result);
        }

        [[nodiscard]] std::unique_ptr<GameScene> NewResultScene()
        {
            const auto launch = store_.Snapshot();
            ResultViewContext display{launch.songTitle, L"Tester", launch.IsValid(), L"Artist"};
            display.backgroundPath = launch.backgroundPath;
            ResultVideo video{ReplayExport::Source{{workers_, texts_, skins_, theme_, visuals_}, launch,
                                                   folder_.Path() / "offsets.txt", Videos()},
                              std::nullopt,
                              Borrowed<ToastStack>(toasts_)};
            auto scene = std::make_unique<ResultScene>(std::move(result_), visuals_, texts_, skins_, theme_, records_,
                                                       std::move(display), nullptr, ResultMusic{}, nullptr,
                                                       std::move(video));
            scene_ = scene.get();
            return scene;
        }

        // A Songs folder with one song: the built-in one's music and a chart of four notes.
        void MakeSong()
        {
            const std::filesystem::path name = L"Takahashi yoko - Angel Dream Handshaking";
            const auto song = folder_.Path() / "Songs" / name;
            std::filesystem::create_directories(song / "Chart" / "Tester - Export");
            std::filesystem::copy(std::filesystem::path("Client/Assets/Songs") / name / "Music", song / "Music",
                                  std::filesystem::copy_options::recursive);
            std::ofstream(song / "Chart" / "Tester - Export" / "Tester - Export.ymp", std::ios::binary)
                << "Version: 1\nPattern Name: Export\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n1/4,2,0\n1/2,1,0\n3/4,2,0\n";
            auto values = options_.Values();
            values.songFolders = SongFolders::Of(folder_.Path() / "Songs");
            Check(!options_.Save(values), "The test's Songs folder is saved.");
        }
        [[nodiscard]] std::unique_ptr<GameScene> NewSongSelect()
        {
            auto scene = std::make_unique<MusicSelectScene>(visuals_, library_, store_, workers_, SongSelectPurpose::Gameplay,
                                                            texts_, options_, skins_, theme_, assets_, seeds_, &results_, &toasts_);
            songSelect_ = scene.get();
            return scene;
        }

        [[nodiscard]] const Visual2DNode *Shown(const std::string_view name) const
        {
            const auto *node = FindOnCanvases(visuals_, name);
            for (const auto *at = node; at != nullptr; at = at->Parent())
                if (!at->IsVisible())
                    return nullptr;
            return node;
        }
        void Click(const std::string_view name)
        {
            const auto *canvas = FindCanvasWith(visuals_, name);
            const auto *button = canvas != nullptr ? FindNamedNode(canvas->Root(), name) : nullptr;
            if (canvas == nullptr || button == nullptr)
                throw std::runtime_error("A button is missing: " + std::string(name));
            const auto bounds = button->BoundsInCanvas();
            const float scale = static_cast<float>(services_->window->ClientSize().height) / canvas->LogicalSize().height;
            pointer_ = {(canvas->LogicalSize().width * 0.5F + bounds.x + bounds.width * 0.5F) * scale,
                        (canvas->LogicalSize().height * 0.5F - bounds.y - bounds.height * 0.5F) * scale};
            InputStateTestAccess::Pointer(input_, pointer_.x, pointer_.y);
            InputStateTestAccess::Button(input_, true);
        }
        void Press(const std::uint16_t key)
        {
            InputStateTestAccess::Press(input_, key, ticks_);
            InputStateTestAccess::Release(input_, key, ticks_ + 1);
        }
        void Next()
        {
            ++phase_;
            frames_ = 0;
        }
        [[nodiscard]] static std::vector<std::filesystem::path> FilesIn(const std::filesystem::path &folder)
        {
            std::vector<std::filesystem::path> files;
            std::error_code missing;
            for (const auto &entry : std::filesystem::directory_iterator(folder, missing))
                files.push_back(entry.path());
            return files;
        }
        [[nodiscard]] std::vector<std::filesystem::path> Files() const { return FilesIn(Videos()); }
        // What song select has put beside the test program since the auto play part began.
        [[nodiscard]] std::vector<std::filesystem::path> NewAutoFiles() const
        {
            auto files = FilesIn(GameVideoDirectory(assets_.ExecutableDirectory()));
            std::erase_if(files, [this](const auto &path) { return std::ranges::find(earlier_, path) != earlier_.end(); });
            return files;
        }

        // While the sample is made: the updates, and now and then the memory.
        void Measure()
        {
            constexpr int MemoryEvery = 256;
            if (!measuring_)
                return;
            if (++updates_ % MemoryEvery == 0)
                mostMemoryMb_ = std::max(mostMemoryMb_, PrivateMemoryMb());
        }
        void MakeSample()
        {
            if (phase_ == 0 && frames_ == 5)
            {
                Click("Result.Export");
                began_ = now_;
                firstMemoryMb_ = mostMemoryMb_ = PrivateMemoryMb();
                measuring_ = true;
                Next();
            }
            if (phase_ != 1 || frames_ < 5 || scene_->Exporting())
                return;
            measuring_ = false;
            const double seconds = now_ - began_;
            const OffscreenImageBuffers buffers = services_->offscreen->ImageBuffers();
            std::printf("window %ux%u: %.0f frames a second, %.0f updates a second\n", sample_->width, sample_->height,
                        windowFrames_ / seconds, updates_ / seconds);
            std::printf("memory %.0f MB at the start, %.0f MB at most; %llu image buffers made, %u held, %u idle\n",
                        firstMemoryMb_, mostMemoryMb_, static_cast<unsigned long long>(buffers.made), buffers.held, buffers.idle);
            const auto files = Files();
            Check(files.size() == 1, "The sample is saved.");
            std::filesystem::copy_file(files.front(), sample_->out, std::filesystem::copy_options::overwrite_existing);
            std::printf("sample made in %.1f s, longest update %.1f ms, %.1f MB\n", now_ - began_, longestUpdate_ * 1000,
                        static_cast<double>(std::filesystem::file_size(sample_->out)) / 1e6);
            verified_ = true;
        }

        // The failed play's video: made once, checked, and kept when a place for it was given.
        void ExportFailure()
        {
            if (phase_ == 0 && frames_ == 5)
            {
                Click("Result.Export");
                began_ = now_;
                Next();
            }
            if (phase_ != 1 || frames_ < 5 || scene_->Exporting())
                return;
            Check(NoImageBuffers(), "A finished export gives back its image buffers.");
            const auto files = Files();
            Check(files.size() == 1 && files.front().extension() == L".mp4", "The failed play's video is saved.");
            VerifyFailure(ReadVideo(files.front()));
            std::printf("failed play's video made in %.2f s\n", now_ - began_);
            if (failed_->out)
                std::filesystem::copy_file(files.front(), *failed_->out, std::filesystem::copy_options::overwrite_existing);
            verified_ = true;
        }
        void VerifyFailure(const Video &video) const
        {
            constexpr double FailureSeconds = GameplaySessionController::FailingDuration, FramesPerSecond = 60;
            const double playSeconds = std::chrono::duration<double>(failedAt_ - Start).count();
            const double seconds = 0.8 + playSeconds + FailureSeconds;
            const auto frames = static_cast<double>(video.times.size());
            // The play may start earlier than the attempt did, never later.
            Check(frames >= seconds * FramesPerSecond - 1 && frames < seconds * FramesPerSecond + 120,
                  "The video lasts as long as the play and its failure: " + std::to_string(video.times.size()));
            // Counted from the video's end, which is the failure's.
            const auto fromEnd = [&video](const double secondsBeforeEnd) -> const std::vector<BYTE> &
            { return video.rows[video.rows.size() - 1 - static_cast<std::size_t>(secondsBeforeEnd * FramesPerSecond)]; };
            const auto &playing = fromEnd(FailureSeconds + 0.1), &cut = fromEnd(FailureSeconds - 1.0), &last = fromEnd(0.0);
            Check(Brightness(playing) > 60, "The play shows until it fails.");
            Check(Difference(playing, cut) > 10, "A second into the failure the screen is cut apart and the word stands on it.");
            Check(Brightness(cut) < Brightness(playing) * 0.8, "The cut screen is darker than the play was.");
            Check(Brightness(last) < 30, "The failure ends dark.");
            // Nothing was hit and the fixture has no music: the only sound is the failure's, from where the play failed.
            const auto failedAt = static_cast<std::size_t>((frames / FramesPerSecond - FailureSeconds) * SoundRate);
            const auto loudest = [&video](const std::size_t from, const std::size_t until)
            {
                float most = 0;
                for (std::size_t at = from; at < until && at < video.sound.size(); ++at)
                    most = std::max(most, std::abs(video.sound[at]));
                return most;
            };
            constexpr std::size_t Margin = SoundRate / 20;
            Check(loudest(0, failedAt - Margin) < 0.005F, "The play itself is silent.");
            Check(loudest(failedAt, failedAt + SoundRate / 2) > 0.05F, "The failure sound is heard where the play failed.");
        }

        void Run()
        {
            using Step = void (ExportClient::*)();
            static constexpr std::array<Step, 10> steps{&ExportClient::Begin, &ExportClient::Finish, &ExportClient::AskToLeave,
                                                       &ExportClient::Stay, &ExportClient::Repeat, &ExportClient::Leave,
                                                       &ExportClient::StartAuto, &ExportClient::FinishAuto,
                                                       &ExportClient::RepeatAuto, &ExportClient::LeaveSongSelect};
            (this->*steps[static_cast<std::size_t>(phase_)])();
        }
        void Begin()
        {
            if (frames_ < 5)
                return;
            Check(Shown("Result.Export") && !Shown("Result.ExportProgress"), "A play with a replay offers its export.");
            canvases_ = visuals_.CanvasCount();
            leases_ = visuals_.LiveLeases();
            Click("Result.Export");
            began_ = now_;
            Next();
        }
        void Finish()
        {
            if (frames_ == 4)
                Check(scene_->Exporting() && Shown("Result.ExportProgress") && !Shown("Result.Export"),
                      "The progress stands in the button's place.");
            if (frames_ < 5 || scene_->Exporting())
                return;
            std::printf("fixture video made in %.2f s\n", now_ - began_);
            Check(NoImageBuffers(), "A finished export gives back its image buffers.");
            Check(toasts_.Count() == 1, "A corner toast tells that the video is saved.");
            Check(Shown("Result.Export") && !Shown("Result.ExportProgress"), "The button is back.");
            const auto files = Files();
            Check(files.size() == 1 && files.front().extension() == L".mp4", "Exactly one video is left in the folder.");
            Check(files.front().filename().wstring().starts_with(L"Export_ fixture - Oni "), "It is named after the play.");
            Verify(ReadVideo(files.front()));
            std::filesystem::remove(files.front());
            Click("Result.Export");
            Next();
        }
        void Verify(const Video &video) const
        {
            Check(video.width == 1280 && video.height == 720, "The video has the window's size.");
            const double seconds = 0.8 + std::chrono::duration<double>(End - Start).count();
            const auto expected = static_cast<double>(video.times.size());
            // The play may start earlier than the attempt did, never later.
            Check(expected >= seconds * 60 - 1 && expected < seconds * 60 + 120, "The video lasts as long as the play: " +
                                                                                     std::to_string(video.times.size()));
            Check(video.times.front() == 0, "The first frame starts at 0.");
            for (std::size_t frame = 1; frame < video.times.size(); ++frame)
                Check(std::abs(static_cast<double>(video.times[frame] - video.times[frame - 1]) - 1e7 / 60) < 5,
                      "Every frame lasts a sixtieth of a second.");
            Check(Difference(video.rows[5], video.rows[46]) < 1.5, "The result stands still for 0.8 s.");
            const double whole = Difference(video.rows[46], video.rows[56]);
            Check(whole > 10, "The play looks different from the result.");
            double before = 0;
            for (std::size_t frame = 48; frame < 54; ++frame)
            {
                const double mixed = Difference(video.rows[46], video.rows[frame]);
                Check(mixed > before && mixed < whole * 1.05, "The result fades evenly into the play.");
                before = mixed;
            }
            // The hits are heard when the play had them, counted from its end, which is the video's.
            const double endSeconds = static_cast<double>(video.times.size()) / 60;
            for (const double hit : HitSeconds)
            {
                const double at = endSeconds - (std::chrono::duration<double>(End).count() - hit);
                const auto from = static_cast<std::size_t>((at - 0.06) * SoundRate), until = static_cast<std::size_t>((at + 0.06) * SoundRate);
                std::size_t heard = from;
                while (heard < until && std::abs(video.sound[heard]) < 0.02F)
                    ++heard;
                const double late = static_cast<double>(heard) / SoundRate - at;
                std::printf("hit at %.3f s is heard %.1f ms after its time\n", hit, late * 1000);
                // The hits are scheduled; what is left is the tone's own rise over the threshold.
                Check(std::abs(late) < 0.0005, "A hit is heard at its time.");
            }
            float loudest = 0;
            for (const float value : video.sound)
                loudest = std::max(loudest, std::abs(value));
            Check(loudest > 0.1F, "The master volume of the speakers does not make the video quiet.");
        }
        void AskToLeave()
        {
            if (frames_ < 5)
                return;
            Check(scene_->Exporting(), "The second export runs.");
            Press(VK_ESCAPE);
            Next();
        }
        void Stay()
        {
            if (frames_ == 3)
            {
                Check(scene_->AsksToLeave() && scene_->Exporting(), "Leaving asks first and the export goes on.");
                Press(VK_ESCAPE);
            }
            if (frames_ != 8)
                return;
            Check(!scene_->AsksToLeave() && scene_->Exporting() && scenes_.CurrentSceneId() == ResultSceneId,
                  "Stay keeps the screen and the export.");
            Click("Result.ExportProgress.Cancel");
            rounds_ = 0;
            Next();
        }
        // Starts and cancels at different moments; nothing of a cancelled export is left.
        void Repeat()
        {
            constexpr int Rounds = 24;
            const int length = 4 + rounds_ * 9;
            if (frames_ == 3)
            {
                Check(!scene_->Exporting() && Shown("Result.Export"), "Cancel stops the export.");
                Check(Files().empty(), "A cancelled export leaves no file.");
                Check(NoImageBuffers(), "A cancelled export gives back its image buffers.");
                Check(visuals_.CanvasCount() == canvases_ && visuals_.LiveLeases() == leases_ + ToastLeases(),
                      "A cancelled export gives back its images: " + std::to_string(visuals_.LiveLeases()));
                if (rounds_ == Rounds)
                    return Next();
                Click("Result.Export");
            }
            if (frames_ == 3 + length)
            {
                if (scene_->Exporting())
                    Click("Result.ExportProgress.Cancel");
                ++rounds_;
                frames_ = 0;
            }
        }
        // Whether no picture of an export keeps a buffer of the engine and none waits for a next frame.
        [[nodiscard]] bool NoImageBuffers() const
        {
            const OffscreenImageBuffers buffers = services_->offscreen->ImageBuffers();
            return buffers.held == 0 && buffers.idle == 0;
        }
        // The icon of the toast that is still on screen.
        [[nodiscard]] std::size_t ToastLeases() const { return toasts_.Count(); }
        void Leave()
        {
            if (frames_ == 3)
                Click("Result.Export");
            if (frames_ == 40)
                Click("Result.Back");
            if (frames_ == 45)
            {
                Check(scene_->AsksToLeave(), "Back asks too.");
                Press(VK_RETURN);
            }
            if (frames_ < 50)
                return;
            Check(scenes_.CurrentSceneId() == LobbySceneId, "Leave goes where the button leads.");
            Check(Files().empty(), "Leaving removes the unfinished file.");
            earlier_ = FilesIn(GameVideoDirectory(assets_.ExecutableDirectory()));
            Next();
        }
        // Play options' Auto card, with Auto itself off.
        void StartAuto()
        {
            if (library_.Selection().CatalogLoading() || library_.Selection().SelectedPattern() == nullptr)
            {
                frames_ = 0;
                return;
            }
            if (frames_ == 5)
            {
                EditPlayOptions(library_.Selection(), [](auto &options) { options.random.enabled = true; });
                Press(VK_F1);
            }
            if (frames_ == 10)
            {
                Check(Shown("PlayOptions.ExportAuto") && !Shown("PlayOptions.ExportProgress"), "The Auto card offers the export.");
                canvases_ = visuals_.CanvasCount();
                Click("PlayOptions.ExportAuto");
            }
            if (frames_ == 14)
            {
                Check(songSelect_->Exporting() && Shown("PlayOptions.ExportProgress") && !Shown("PlayOptions.ExportAuto"),
                      "The progress stands in the button's place.");
                Check(!library_.Selection().CurrentPlayOptions().autoPlay, "Auto itself stays off.");
                Press(VK_ESCAPE);
            }
            if (frames_ < 18)
                return;
            Check(!Shown("PlayOptions.Overlay") && songSelect_->Exporting(), "The export goes on behind the closed panel.");
            Next();
        }
        void FinishAuto()
        {
            if (songSelect_->Exporting())
                return;
            Check(seeds_.Draws() == 1, "The whole video, result and play, has the one seed drawn for it.");
            const auto files = NewAutoFiles();
            Check(files.size() == 1 && toasts_.Count() >= 1, "The auto play is saved and a toast tells it.");
            const Video video = ReadVideo(files.front());
            std::filesystem::remove(files.front());
            Check(video.width == 1280 && video.height == 720, "It has the window's size.");
            Check(video.times.size() > 48 + 90, "It holds the result and the chart: " + std::to_string(video.times.size()));
            Check(Difference(video.rows[5], video.rows[46]) < 1.5 && Difference(video.rows[46], video.rows[56]) > 10,
                  "It starts with the result and goes on to the play.");
            float loudest = 0;
            for (const float value : video.sound)
                loudest = std::max(loudest, std::abs(value));
            Check(loudest > 0.1F, "The auto play is heard.");
            rounds_ = 0;
            Next();
        }
        // Started from the panel and cancelled there at different moments.
        void RepeatAuto()
        {
            constexpr int Rounds = 12;
            if (frames_ == 1 && rounds_ == 0)
                Press(VK_F1);
            if (frames_ == 5)
            {
                Check(!songSelect_->Exporting() && Shown("PlayOptions.ExportAuto"), "Cancel stops the export.");
                Check(NewAutoFiles().empty() && visuals_.CanvasCount() == canvases_, "A cancelled export leaves nothing.");
                Click("PlayOptions.ExportAuto");
                if (rounds_ == Rounds)
                    return Next();
            }
            if (frames_ == 9 + rounds_ * 9)
            {
                if (songSelect_->Exporting())
                    Click("PlayOptions.ExportProgress.Cancel");
                ++rounds_;
                frames_ = 1;
            }
        }
        void LeaveSongSelect()
        {
            if (frames_ == 3)
                Press(VK_ESCAPE); // The panel.
            if (frames_ == 6)
                Press(VK_RETURN); // GO.
            if (frames_ == 10)
            {
                Check(songSelect_->AsksToLeave() && songSelect_->Exporting(), "GO asks first and the export goes on.");
                Press(VK_ESCAPE);
            }
            if (frames_ == 14)
            {
                Check(!songSelect_->AsksToLeave() && songSelect_->Exporting() && scenes_.CurrentSceneId() == LobbySceneId,
                      "Stay keeps song select and the export.");
                Press(VK_ESCAPE);
            }
            if (frames_ == 18)
            {
                Check(songSelect_->AsksToLeave(), "Back asks too.");
                Press(VK_RETURN);
            }
            if (frames_ < 24)
                return;
            Check(scenes_.CurrentSceneId() == LogoSceneId && !songSelect_->Exporting(), "Leave goes where the key leads.");
            Check(NewAutoFiles().empty(), "Leaving removes the unfinished file.");
            verified_ = true;
        }

        bool &verified_;
        std::optional<Sample> sample_;
        std::optional<FailedPlay> failed_;
        RhythmTime failedAt_{}; // Where the failed fixture ended; the result itself goes to the result screen.
        // What MakeSample measures from the click to the saved file.
        bool measuring_{};
        int updates_{}, windowFrames_{};
        double firstMemoryMb_{}, mostMemoryMb_{};
        const BuiltInAssets assets_ = InstallTestAssets();
        const ScopedTestFolder folder_{std::filesystem::current_path() / "build" / "video-export-tests", L"export"};
        const UiFonts fonts_{assets_};
        UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        TextCatalog texts_{assets_};
        ChartLoadWorkers workers_;
        RecordWriter records_;
        AudioPlaybackManager playback_;
        ScreenVisual2DManager visuals_;
        NoFolders folders_;
        ToastStack toasts_{fonts_, skins_, folders_};
        GameplayLaunchStore store_;
        OptionSettings options_{folder_.Path() / "Option.ini", assets_};
        ChartDifficulties difficulties_{std::nullopt, DifficultyRules{}};
        SongLibrary library_{playback_, options_, assets_, workers_, difficulties_, SongFolders::Screen::Gameplay};
        CountedSeeds seeds_;
        PlayResultSlot results_;
        std::optional<EngineServices> services_;
        std::unique_ptr<IPlayResult> result_;
        ResultScene *scene_{};
        MusicSelectScene *songSelect_{};
        std::vector<std::filesystem::path> earlier_;
        InputState input_;
        Point pointer_{-10, -10};
        std::int64_t ticks_{};
        double now_{}, began_{}, longestUpdate_{};
        int phase_{}, frames_{}, rounds_{};
        std::size_t canvases_{}, leases_{};
        // Declared last: the Scenes it makes borrow everything above, and go first.
        SceneManager scenes_;
    };
} // namespace

int wmain(const int argc, wchar_t **argv)
{
    ReportTestFailuresWithoutWindows();
    std::optional<Sample> sample;
    if (argc >= 5 && std::wstring_view(argv[1]) == L"--sample")
    {
        sample = {argv[2], argv[3], argv[4], std::nullopt};
        if (argc > 5)
            sample->background = argv[5];
        if (argc > 7)
        {
            sample->width = static_cast<std::uint32_t>(std::wcstoul(argv[6], nullptr, 10));
            sample->height = static_cast<std::uint32_t>(std::wcstoul(argv[7], nullptr, 10));
        }
    }
    // --failed [video.mp4]: the export of a play that failed, kept at the path when one is given.
    std::optional<FailedPlay> failed;
    if (argc >= 2 && std::wstring_view(argv[1]) == L"--failed")
        failed = FailedPlay{argc > 2 ? std::optional<std::filesystem::path>{argv[2]} : std::nullopt};
    if (FAILED(MFStartup(MF_VERSION)))
        return 1;
    bool verified = false;
    const int exitCode = PhantomCore::Run(std::make_unique<ExportClient>(verified, std::move(sample), std::move(failed)));
    static_cast<void>(MFShutdown());
    if (exitCode != 0 || !verified)
    {
        std::fprintf(stderr, "Video export tests failed.\n");
        return 1;
    }
    std::printf("Video export tests passed.\n");
    return 0;
}

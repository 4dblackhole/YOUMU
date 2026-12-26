#include "../Rhythm/Submodules/AllNotesReplay.h"
#include "App/AssetPaths.h"
#include "Audio/GameplayAudioRouter.h"
#include "GameScene/RhythmTestScene/Submodules/GameplayPresenter.h"
#include "Presentation/Gameplay/GameplaySupport.h"
#include "GameScene/ResultScene/Submodules/ResultViewFactory.h"
#include "Presentation/ModePresentation.h"
#include "PhantomCore.h"
#include "TestAssets.h"
#include <algorithm>
#include <chrono>
#include <optional>
#include <thread>
#include "../TestFailureReporting.h"
#include "Utf8/Utf8.h"
#include "TestAudioMiddleware.h"

using namespace PhantomCore;

using tests::Require;

namespace
{
    std::size_t NoteRootCount(const Visual2DNode &node)
    {
        std::size_t count = node.Name().starts_with("Lane.Note.") ? 1 : 0;
        for (const auto &child : node.Children())
            count += NoteRootCount(*child);
        return count;
    }
    Visual2DNode &ProgressFill(Visual2DNode &root)
    {
        for (const auto &child : root.Children())
            if (child->Name() == "Hud.GameProgress")
                for (const auto &part : child->Children())
                    if (part->Name() == "Progress.Fill")
                        return *part;
        throw std::runtime_error("Actual gameplay must create the progress fill.");
    }
    // Without a filter, the replay uses its default song.
    bool MatchesSongFilter(const std::filesystem::path &metadataPath, const std::string &songFilter)
    {
        if (songFilter.empty())
            return metadataPath.filename() == "Takahashi yoko - Angel Dream Handshaking.ymm";
        return utf8::GenericPathToUtf8Lossy(metadataPath).find(songFilter) != std::string::npos;
    }
    class ReplayGame final : public IGameClient
    {
      public:
        ReplayGame(bool &verified, std::size_t &frames, bool effects, std::string songFilter, bool fullResult)
            : presenter_(visuals_, texts_, skin_, fonts_), audio_(playback_), verified_(verified), frames_(frames), effects_(effects), songFilter_(std::move(songFilter)), fullResult_(fullResult)
        {
        }

        EngineConfig GetEngineConfig() const override
        {
            EngineConfig config;
            config.windowTitle = L"All-notes gameplay regression";
            config.showWindow = fullResult_;
            if (fullResult_) { config.windowWidth = 1920; config.windowHeight = 1080; }
            config.renderRateOverrideHz = 60;
            // A shown full-result run keeps its 60 frames a second behind another window.
            config.backgroundRenderRateHz = std::nullopt;
            config.audio.allowNoSoundFallback = false;
            UseTestAudioMiddleware(config);
            return config;
        }

        void Initialize(const EngineServices &services) override
        {
            services_.emplace(services);
            visuals_.Initialize(services.visual2DRendering,
                                {static_cast<float>(services.window.ClientSize().width),
                                 static_cast<float>(services.window.ClientSize().height)});
            const auto root = assets_.UserSongsRoot();
            const auto catalog = SongCatalog{}.Load(root);
            const SongCatalogEntry *song = nullptr;
            for (const auto &entry : catalog.songs)
                if (MatchesSongFilter(entry.metadataPath, songFilter_))
                    song = &entry;
            if (!song)
                throw std::runtime_error("Actual engine replay requires the selected catalog song.");
            if (!song->music.names.empty()) resultContext_.songTitle = utf8::ToWideOr(song->music.names.front(), L"");
            if (!song->music.artists.empty()) resultContext_.songArtist = utf8::ToWideOr(song->music.artists.front(), L"");
            if (!song->patterns.empty() && !song->patterns.front().pattern.makers.empty())
                resultContext_.patternCreator = utf8::ToWideOr(song->patterns.front().pattern.makers.front().name, L"");
            const auto charts = root / "Takahashi yoko - Angel Dream Handshaking/Chart";
            auto loaded = TaikoMode{}.LoadSession(!songFilter_.empty() ? song->patterns.front().patternPath : charts / (effects_
                ? "Unknown - YME Effects Verification/angeldream [effects test].ymp"
                : "Unknown - All Notes Verification/angeldream [all notes test].ymp"));
            Require(loaded.Succeeded(), "All-notes gameplay chart must load.");
            session_ = std::move(loaded.session);
            automation_.emplace(*session_);
            Require(!effects_ || session_->Gear().Lanes().front().Notes().size() == 15,
                    "Effects replay must load the effect fixture, not the all-notes fixture.");
            std::cout << (effects_ ? "Replay fixture: YME effects\n" : "Replay fixture: all notes\n");
            replay_ = std::make_unique<tests::AllNotesReplay>(*session_, !effects_ && songFilter_.empty());
            if (!songFilter_.empty())
            {
                std::uint64_t sourceFrames{}, attack = UINT64_MAX;
                std::uint32_t sourceRate{};
                const auto undecoded = TryDecodeAudioPcm(song->audioPath, {}, [&](auto channels, auto rate, auto samples) {
                    sourceRate = rate;
                    for (std::size_t i = 0; i < samples.size(); ++i)
                        if (attack == UINT64_MAX && std::abs(samples[i]) > .0316227766F)
                            attack = sourceFrames + i / channels;
                    sourceFrames += samples.size() / channels;
                });
                Require(!undecoded, undecoded.value_or(""));
                const auto note = session_->Gear().Lanes().front().Notes().front().Timing();
                const double attackMs = static_cast<double>(attack) * 1000 / sourceRate;
                Require(std::abs(note.count() / 1000.0 - attackMs) < 1,
                        "Actual gameplay note timing must match the normalized PCM attack within 1 ms.");
                std::cout << "Canonical gameplay timing: first_note_ms=" << note.count() / 1000.0
                          << " pcm_attack_ms=" << attackMs << '\n';
            }
            // No frame runs inside Initialize, so the renderer is told to finish the reads the presenter asked for.
            static_cast<void>(presenter_.PrepareAssets());
            services.visual2DRendering.FinishImageLoads();
            Require(presenter_.PrepareAssets(), "The play screen's skin images must be read.");
            presenter_.Initialize(services, *session_);
            Require(NoteRootCount(visuals_.FindCanvas(1)->Root()) == 0,
                    "Session entry must not eagerly construct every note visual.");
            presenter_.SetVisible(true);
            RegisterAudio(services.audio, song->audioPath);
            const auto readyDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            auto preparation = audio_.PrepareResources();
            while (preparation == AudioResourceState::Loading &&
                   std::chrono::steady_clock::now() < readyDeadline)
            {
                services.audio.Update();
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                preparation = audio_.PrepareResources();
            }
            Require(preparation == AudioResourceState::Ready && audio_.LastError().empty(),
                    "Async gameplay resources must become ready before clock anchoring.");
            const auto initial = presenter_.InitialTimelineTime();
            const auto clock = services.audio.CaptureClockSnapshot();
            timer_.Start(clock.performanceCounterTicks, clock.performanceCounterFrequency, initial);
            timer_.AnchorDspClock(initial, clock.dspClock, clock.sampleRate);
            InternedNameTable names; // Lives while the music is scheduled below.
            const std::array music{AudioCueRequest{.sound = names.Intern("Music.Track"), .bus = names.Intern("Music")}};
            audio_.Schedule(music, timer_);
            Require(audio_.LastError().empty(), "Music must schedule on the real audio backend.");
        }

        bool Update(const UpdateContext &context) override
        {
            visuals_.Update(context.deltaSeconds);
            if (resultView_)
            {
                static_cast<void>(resultView_->Update(context.input, context.deltaSeconds));
                return context.totalSeconds - resultStartedSeconds_ < 60;
            }
            const auto time = timer_.Now(context.audio.CaptureClockSnapshot().performanceCounterTicks);
            const auto result = replay_->Advance(*session_, time);
            presenter_.AdvanceEffects(context.deltaSeconds);
            const bool keyPressed = std::ranges::any_of(result.events,
                [](const NoteEvent &event) { return event.inputAction.has_value(); });
            sawInput_ = sawInput_ || keyPressed;
            presenter_.ApplyFeedback({.keyPressed = keyPressed, .result = result});
            presenter_.UpdatePresentation(time, *automation_);
            const auto *progressSprite = ProgressFill(visuals_.FindCanvas(1)->Root())
                                             .GetComponent<SpriteVisualComponent>();
            if (!progressSprite)
                throw std::runtime_error("Actual progress fill requires a Sprite component.");
            const float progress = progressSprite->UvScale().x;
            Require(progress >= 0 && progress <= 1, "Rendered progress must remain within the track.");
            sawPartialProgress_ = sawPartialProgress_ || (progress > 0 && progress < 1);
            audio_.PlayNow(result.audioCues);
            audio_.ApplyAutomation(automation_->Evaluate(time), time);
            audio_.Update();
            playback_.Update();
            Require(audio_.LastError().empty(), "Real hit/tick/pop playback must have no audio error.");
            Require(context.totalSeconds < (fullResult_ ? 240 : 40), "Actual gameplay replay timed out.");
            if (!fullResult_ && !songFilter_.empty() && time >= RhythmTime{4'000'000})
            {
                Require(sawInput_ && sawPartialProgress_, "The selected song must render, judge and play its opening notes.");
                verified_ = true;
                return false;
            }
            if (time >= replay_->End())
            {
                replay_->Verify(*session_);
                Require(sawPartialProgress_ && progress == 1,
                        "Real playback must advance the progress bar and finish at the last note/tail.");
                if (fullResult_)
                {
                    result_ = session_->TakeResult(PlayEndReason::Completed, time);
                    presenter_.Shutdown();
                    audio_.Shutdown();
                    resultView_ = CreateResultView(*result_, visuals_, texts_, skin_, theme_, resultContext_);
                    resultView_->Initialize(*services_);
                    resultView_->SetVisible(true);
                    resultStartedSeconds_ = context.totalSeconds;
                    verified_ = true;
                    std::cout << "Full result ready: notes=" << result_->Summary().processedNotes
                              << " accuracy=" << result_->Summary().accuracy.Percent() << std::endl;
                    return true;
                }
                presenter_.UpdatePresentation(time + RhythmDuration{1'000'000}, *automation_);
                Require(NoteRootCount(visuals_.FindCanvas(1)->Root()) == 0,
                        "Expired note subtrees must not accumulate during play.");
                session_->Reset();
                presenter_.ApplyFeedback(GameplayVisualReset{});
                presenter_.UpdatePresentation(session_->Gear().Lanes().front().Notes().front().Timing(), *automation_);
                Require(NoteRootCount(visuals_.FindCanvas(1)->Root()) > 0,
                        "Reset/backward presentation must recreate visible notes from cached images.");
                verified_ = true;
                return false;
            }
            return true;
        }

        void Render(const RenderContext &context) override
        {
            visuals_.Render(context);
            ++frames_;
        }
        void OnResize(std::uint32_t width, std::uint32_t height) override
        {
            visuals_.OnResize(width, height);
            if (resultView_) resultView_->OnResize(width, height);
            else presenter_.OnResize();
        }
        void Shutdown() noexcept override
        {
            if (resultView_) resultView_->Shutdown();
            resultView_.reset();
            result_.reset();
            presenter_.Shutdown();
            audio_.Shutdown();
            replay_.reset();
            session_.reset();
            visuals_.Shutdown();
            playback_.StopAll();
        }

      private:
        void RegisterAudio(AudioSystem &system, const std::filesystem::path &music)
        {
            const auto require = [](const std::optional<std::string> &failure, const std::string &what) {
                Require(!failure, what + ": " + failure.value_or(std::string{}));
            };
            require(audio_.Initialize(system), "Audio initialization");
            // Use the production registry: one decoded sample/native channel per file.
            for (const auto &sound : TaikoPresentation.hitSounds)
            {
                const std::vector<SoundId> ids(sound.soundIds.begin(), sound.soundIds.end());
                require(audio_.RegisterSoundAliases(ids, ModeHitSound(skin_, TaikoPresentation.hitSoundFolder,
                        sound.file),
                                                    AudioLoadMode::SampleAsync),
                        "Sample registration");
            }
            for (const auto &[id, path] : session_->HitSoundFiles())
                require(audio_.RegisterSound(id, path, AudioLoadMode::SampleAsync), "YME sample registration");
            audio_.PrepareAutomation(session_->Effects());
            require(audio_.RegisterSound("Music.Track", music, AudioLoadMode::StreamAsync), "Music registration");
            std::cout << "Actual audio output: " << static_cast<int>(system.ActiveOutput()) << '\n';
        }

        AudioPlaybackManager playback_;
        ScreenVisual2DManager visuals_;
        // The assets, fonts and skin selection the fixture lends, as wWinMain and the game client do; declared
        // before what borrows them.
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        TextCatalog texts_{assets_};
        SkinSetSelection skin_{assets_};
        std::unique_ptr<PlaySession> session_;
        std::optional<AutomationPlayback> automation_; // Borrows session_.
        std::unique_ptr<tests::AllNotesReplay> replay_;
        GameplayPresenter presenter_;
        GameplayAudioRouter audio_;
        RhythmTimer timer_;
        bool &verified_;
        std::size_t &frames_;
        bool effects_{};
        bool sawPartialProgress_{};
        bool sawInput_{};
        std::string songFilter_;
        bool fullResult_{};
        std::optional<EngineServices> services_;
        ResultViewContext resultContext_;
        std::unique_ptr<IPlayResult> result_;
        std::unique_ptr<IResultView> resultView_;
        double resultStartedSeconds_{};
    };
} // namespace

int main(int argc, char** argv)
{
    ReportTestFailuresWithoutWindows();
    try
    {
        bool verified = false;
        std::size_t frames = 0;
#if defined(TEST_YME_EFFECTS)
        constexpr bool effects = true;
#else
        constexpr bool effects = false;
#endif
        const bool fullResult = argc > 2 && std::string_view(argv[2]) == "--full-result";
        const int exitCode = Run(std::make_unique<ReplayGame>(verified, frames, effects, argc > 1 ? argv[1] : "", fullResult));
        Require(exitCode == 0 && verified && frames > 100,
                "Actual engine must render and complete the entire gameplay replay.");
        std::cout << "D3D12/FMOD gameplay replay passed: " << frames << " rendered frames.\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Gameplay replay failure: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}

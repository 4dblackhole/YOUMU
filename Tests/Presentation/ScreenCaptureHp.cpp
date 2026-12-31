#include "ScreenCaptureHp.h"

#include "App/SkinSetSelection.h"
#include "GameScene/ResultScene/Submodules/ResultViewFactory.h"
#include "GameScene/MusicSelectScene/Submodules/RecordPerfectLamp.h"
#include "GameScene/RhythmTestScene/Submodules/GameplayHpView.h"
#include "Gauge/PlayHp.h"
#include "Presentation/NodeParts.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiFonts.h"
#include "Presentation/UiModal.h"
#include "Presentation/UiTheme.h"
#include "Taiko/Results/TaikoPlayResult.h"
#include "TestAssets.h"
#include "Texts/TextCatalog.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <optional>
#include <utility>
#include <vector>

using namespace PhantomCore;

namespace
{
    constexpr std::uint32_t Width = 1280, Height = 720;
    // The frame that is saved is drawn this long after the start: images are read on worker threads.
    constexpr double SettleSeconds = 2.0, TimeoutSeconds = 30.0;
    constexpr std::int64_t Second = 1'000'000;

    // One row of the gauge screen: what the play's gauge shows, and what is written beside it.
    struct GaugeRow
    {
        const wchar_t *caption;
        HpGaugeKind kind;
        double percent;
        bool locked;
    };
    constexpr std::array<GaugeRow, 10> GaugeRows{{{L"Easy 45%", HpGaugeKind::Easy, 45, false},
                                                  {L"Easy 78%", HpGaugeKind::Easy, 78, false},
                                                  {L"Normal 45%", HpGaugeKind::Normal, 45, false},
                                                  {L"Normal 78%", HpGaugeKind::Normal, 78, false},
                                                  {L"Hard 64%", HpGaugeKind::Hard, 64, false},
                                                  {L"Lunatic 38%", HpGaugeKind::Lunatic, 38, false},
                                                  {L"Floating: Lunatic 6%", HpGaugeKind::Lunatic, 6, false},
                                                  {L"Floating: Hard 46%", HpGaugeKind::Hard, 46, false},
                                                  {L"Floating: Normal 52%", HpGaugeKind::Normal, 52, false},
                                                  {L"Hard 64%, HP off", HpGaugeKind::Hard, 64, true}}};

    // One row of the Floating screen: how far a play of 1200 notes went that missed the first 13 in a row, which ends
    // Lunatic and Hard, and then every `missEvery`th. The gauges count it themselves.
    struct FloatingRow
    {
        const wchar_t *caption;
        std::size_t settled, missEvery;
    };
    constexpr std::size_t FloatingNotes = 1200, FloatingFirstMisses = 13, NoMoreMisses = 10'000;
    constexpr std::array<FloatingRow, 7> FloatingRows{{{L"Playing", 146, NoMoreMisses},
                                                       {L"Playing", 353, NoMoreMisses},
                                                       {L"Playing", 493, NoMoreMisses},
                                                       {L"Playing", 1199, 20},
                                                       {L"Ended", 1200, 20},
                                                       {L"Ended", 1200, 30},
                                                       {L"Ended", 1200, 12}}};
    [[nodiscard]] HpShown PlayedFloating(const FloatingRow &row)
    {
        std::vector<HpNoteDefinition> notes;
        for (NoteId id = 1; id <= FloatingNotes; ++id)
            notes.push_back({id, {NoteAccuracyKind::TimingHits, 1, 0}, RhythmDuration{23'500}, RhythmDuration{54'500}});
        PlayHp hp(HpGaugeSetOf(HpGaugeKind::Floating), HpGaugeKind::Floating, notes);
        for (std::size_t note = 0; note < row.settled; ++note)
        {
            const bool missed = note < FloatingFirstMisses || (note - FloatingFirstMisses) % row.missEvery == row.missEvery - 1;
            NoteProcessResult result;
            const RhythmTime time{static_cast<std::int64_t>(note)};
            if (!missed)
                result.events.push_back({.noteId = notes[note].id,
                                         .type = NoteEventType::HitAccepted,
                                         .judgement = {.grade = JudgementGrade::Max},
                                         .eventTime = time});
            result.events.push_back({.noteId = notes[note].id,
                                     .type = missed ? NoteEventType::Missed : NoteEventType::Completed,
                                     .eventTime = time});
            hp.Consume(result, !missed);
        }
        return *hp.Shown();
    }
    [[nodiscard]] std::wstring NamedPercent(const HpGaugeState &gauge)
    {
        const std::string_view name = FindHpGauge(gauge.kind)->name;
        return std::format(L" {} {:.0f}%", std::wstring(name.begin(), name.end()), gauge.percent);
    }

    // One state of a record's band: its name in the text table and its colour, as SongRecordView has them. Without a
    // colour it is the lamp of a 100% play, which moves; a still picture shows moments of it side by side.
    struct Lamp
    {
        const char *textKey;
        std::optional<Color> color;
    };
    constexpr std::array<Lamp, 8> Lamps{{{"Records.failed", ui_colors::theme::Danger},
                                         {"Records.practice", ui_colors::theme::InkSoft},
                                         {"Records.clearedEasy", ui_colors::theme::ClearedEasy},
                                         {"Records.clearedNormal", ui_colors::theme::ClearedNormal},
                                         {"Records.clearedHard", ui_colors::theme::ClearedHard},
                                         {"Records.clearedLunatic", ui_colors::theme::ClearedLunatic},
                                         {"Records.fullCombo", ui_colors::theme::FullCombo},
                                         {"Records.perfect", std::nullopt}}};

    // A curve that loses `decrease` now and then and recovers in between, from `start` until it is empty or `seconds`
    // have passed.
    [[nodiscard]] std::vector<HpHistoryPoint> CurveOf(const double start, const double decrease, const int every,
                                                      const int seconds)
    {
        std::vector<HpHistoryPoint> curve;
        double percent = start;
        for (int half = 1; half <= seconds * 2 && percent > 0; ++half)
        {
            percent = half % every == 0 ? std::max(0.0, percent - decrease) : std::min(100.0, percent + 0.45);
            curve.push_back({RhythmTime{half * Second / 2}, percent});
        }
        return curve;
    }

    // A play of 1200 notes as its result screen needs it.
    [[nodiscard]] TaikoPlayResult PlayedResult()
    {
        TaikoPlayResult result;
        auto &summary = result.summary;
        summary.patternName = "Inner Oni";
        summary.totalNotes = summary.processedNotes = 1200;
        summary.endReason = PlayEndReason::Completed;
        summary.initialTime = RhythmTime{-2 * Second};
        result.okCount = 12;
        result.poorCount = 3;
        return result;
    }
    // A Floating play: Lunatic ended, Hard lasted and decides.
    [[nodiscard]] TaikoPlayResult FloatingResult()
    {
        TaikoPlayResult result = PlayedResult();
        auto &summary = result.summary;
        summary.accuracy = AccuracyScore::FromUnits(97'531'400);
        summary.score = summary.accuracy.Units();
        summary.maximumCombo = 512;
        summary.endTime = RhythmTime{120 * Second};
        summary.hpHistory = CurveOf(100, 9, 19, 120);
        summary.hpGauges = {{HpGaugeKind::Lunatic, 0, true, false},
                            {HpGaugeKind::Hard, summary.hpHistory->back().percent, true, true},
                            {HpGaugeKind::Normal, 96, true, true},
                            {HpGaugeKind::Easy, 100, true, true}};
        summary.judgedHpGauge = HpGaugeKind::Hard;
        result.judgements = {905, 180, 85, 18, 2, 10};
        return result;
    }
    // A Floating play that Easy decided: Lunatic and Hard ended, Normal stayed below its clear line.
    [[nodiscard]] TaikoPlayResult EasyResult()
    {
        TaikoPlayResult result = PlayedResult();
        auto &summary = result.summary;
        summary.accuracy = AccuracyScore::FromUnits(88'402'100);
        summary.score = summary.accuracy.Units();
        summary.maximumCombo = 214;
        summary.endTime = RhythmTime{120 * Second};
        summary.hpHistory = CurveOf(30, 1.5, 9, 120);
        summary.hpGauges = {{HpGaugeKind::Lunatic, 0, true, false},
                            {HpGaugeKind::Hard, 0, true, false},
                            {HpGaugeKind::Normal, 41, true, false},
                            {HpGaugeKind::Easy, summary.hpHistory->back().percent, true, true}};
        summary.judgedHpGauge = HpGaugeKind::Easy;
        result.judgements = {640, 250, 150, 60, 10, 90};
        return result;
    }
    // A play with Hard chosen that ran out in the middle of the song.
    [[nodiscard]] TaikoPlayResult RanOutResult()
    {
        TaikoPlayResult result = PlayedResult();
        auto &summary = result.summary;
        summary.playOptions.hpGauge = HpGaugeKind::Hard;
        summary.accuracy = AccuracyScore::FromUnits(31'204'700);
        summary.score = summary.accuracy.Units();
        summary.maximumCombo = 96;
        summary.hpHistory = CurveOf(100, 9, 5, 120);
        summary.endTime = summary.hpHistory->back().time;
        summary.hpGauges = {{HpGaugeKind::Hard, 0, true, false}};
        summary.judgedHpGauge = HpGaugeKind::Hard;
        result.judgements = {300, 60, 30, 12, 6, 792};
        return result;
    }

    // Draws one of the HP screens and saves the frame, as ScreenCapture.cpp's client does for the options drawer.
    class HpCaptureClient final : public IGameClient
    {
      public:
        using Make = void (HpCaptureClient::*)(const EngineServices &);

        HpCaptureClient(const Make make, std::filesystem::path out, CaptureOutcome &outcome)
            : make_(make), out_(std::move(out)), outcome_(outcome)
        {
        }

        EngineConfig GetEngineConfig() const override
        {
            EngineConfig config;
            config.windowTitle = L"YOUMU.ScreenCapture";
            config.showWindow = false;
            config.windowWidth = Width;
            config.windowHeight = Height;
            // A hidden window is behind every other one; the capture must not wait for the background rate.
            config.backgroundRenderRateHz = std::nullopt;
            config.audio.preferredBackend = AudioOutputBackend::NoSound;
            return config;
        }

        void Initialize(const EngineServices &services) override
        {
            visuals_.Initialize(*services.visual2DRendering, {Width, Height});
            (this->*make_)(services);
        }

        bool Update(const UpdateContext &context) override
        {
            if (view_)
                static_cast<void>(view_->Update(input_, context.deltaSeconds));
            settled_ = context.totalSeconds >= SettleSeconds;
            if (save_ != nullptr && save_->Finished())
            {
                const ImageFileResult &result = save_->Result();
                outcome_.saved = result.outcome == ImageFileOutcome::Saved;
                if (!outcome_.saved)
                    outcome_.failure = "the frame was not saved (" + std::string(result.step) + ")";
                return false;
            }
            if (context.totalSeconds > TimeoutSeconds)
                outcome_.failure = "no frame was saved in time";
            return context.totalSeconds <= TimeoutSeconds;
        }

        void Render(const RenderContext &context) override
        {
            visuals_.Render(context);
            if (settled_ && save_ == nullptr)
                save_ = context.SaveImageFile(out_);
        }

        void OnResize(const std::uint32_t width, const std::uint32_t height) override { visuals_.OnResize(width, height); }

        void Shutdown() noexcept override
        {
            if (view_)
                view_->Shutdown();
            view_.reset();
            for (GameplayHpView &gauge : gauges_)
                gauge.Shutdown();
            lamps_.clear();
            band_ = {};
            canvas_ = {};
            visuals_.Shutdown();
        }

        void MakeGauges(const EngineServices &)
        {
            auto &root = MakeCanvas(ui_colors::theme::Letterbox);
            for (std::size_t row = 0; row < GaugeRows.size(); ++row)
            {
                const HpShown shown{{.kind = GaugeRows[row].kind, .percent = GaugeRows[row].percent}, std::nullopt};
                MakeGauge(root, row, GaugeRows[row].caption, {shown, GaugeRows[row].locked});
            }
        }
        void MakeFloatingGauges(const EngineServices &)
        {
            auto &root = MakeCanvas(ui_colors::theme::Letterbox);
            for (std::size_t row = 0; row < FloatingRows.size(); ++row)
            {
                const HpShown shown = PlayedFloating(FloatingRows[row]);
                std::wstring caption = FloatingRows[row].caption + NamedPercent(shown.gauge);
                if (shown.behind)
                    caption += NamedPercent(*shown.behind);
                MakeGauge(root, row, caption.c_str(), {shown, false});
            }
        }
        void MakeFloatingResult(const EngineServices &services) { MakeResult(services, FloatingResult()); }
        void MakeEasyResult(const EngineServices &services) { MakeResult(services, EasyResult()); }
        void MakeRanOutResult(const EngineServices &services) { MakeResult(services, RanOutResult()); }
        void MakeLamps(const EngineServices &)
        {
            auto &root = MakeCanvas(ui_colors::theme::Surface);
            band_ = LeaseSkinImage(visuals_, skin_, skin_.Image("MusicSelect", "Records.Band"));
            // Rows of a record row's size, so the bands are as large as in the record list.
            constexpr float Left = -420, RowWidth = 336, RowHeight = 52, Gap = 14, Top = 250;
            // The moments of the moving lamp stand this far apart, right of its row.
            constexpr float MomentGap = 26;
            constexpr int Moments = 12;
            for (std::size_t row = 0; row < Lamps.size(); ++row)
            {
                const float y = Top - static_cast<float>(row) * (RowHeight + Gap);
                const bool moving = !Lamps[row].color.has_value();
                // The last moment first: each holder is a row wide and lies over the ones right of it, up to their lamps.
                for (int moment = (moving ? Moments : 1) - 1; moment >= 0; --moment)
                {
                    // The first holder is the row's plate; the others hold a lamp alone on the backdrop.
                    auto &holder = CreatePanel(root, {Left + MomentGap * static_cast<float>(moment), y, RowWidth, RowHeight});
                    holder.GetComponent<SpriteVisualComponent>()->SetTint(moment == 0 ? ui_colors::theme::Chip
                                                                                      : ui_colors::theme::Surface);
                    auto &band = CreateSprite(holder, {0, 0, RowWidth, RowHeight}, band_.Get(), "Status");
                    band.GetComponent<SpriteVisualComponent>()->SetTint(Lamps[row].color.value_or(ui_colors::theme::PerfectEdge));
                    if (moving)
                        lamps_.emplace_back(holder, band_.Get(), Float2{RowWidth, RowHeight})
                            .Show(static_cast<float>(moment) / Moments);
                }
                Caption(root, std::wstring(texts_.Get(Lamps[row].textKey)).c_str(), {Left + 20, y + 14, RowWidth - 60, 24},
                        ui_colors::theme::Ink);
            }
        }

      private:
        void MakeGauge(Visual2DNode &root, const std::size_t row, const wchar_t *const caption, const GameplayHpState &state)
        {
            constexpr float Left = -600, GaugeLeft = -300, RowHeight = 62, Top = 250;
            const float y = Top - static_cast<float>(row) * RowHeight;
            Caption(root, caption, {Left, y, GaugeLeft - Left - 20, 24}, ui_colors::theme::Surface);
            GameplayHpView &gauge = gauges_[row];
            gauge.Initialize(visuals_, skin_, root);
            // The frame's left edge is half the given width left of the middle, 16 above the given line.
            gauge.SetLayout(-GaugeLeft * 2, y - 16);
            gauge.Update(state);
        }
        [[nodiscard]] Visual2DNode &MakeCanvas(const Color backdrop)
        {
            ScreenCanvasSettings screen;
            screen.referenceSize = {static_cast<float>(Width), static_cast<float>(Height)};
            screen.visible = true;
            canvas_ = visuals_.CreateOwnedCanvas(screen);
            auto &root = ui_node::RequireCanvas(canvas_).Root();
            Plate(root, {-static_cast<float>(Width) / 2, -static_cast<float>(Height) / 2, static_cast<float>(Width),
                         static_cast<float>(Height)}, backdrop);
            return root;
        }
        void Plate(Visual2DNode &root, const Rect bounds, const Color color)
        {
            CreatePanel(root, bounds).GetComponent<SpriteVisualComponent>()->SetTint(color);
        }
        void Caption(Visual2DNode &root, const wchar_t *const text, const Rect bounds, const Color color)
        {
            auto &caption = ui_modal::CreateText(fonts_, root, "Caption", 16, 700, color);
            ui_modal::SetText(fonts_, caption, text);
            caption.SetBounds(bounds);
        }
        void MakeResult(const EngineServices &services, TaikoPlayResult result)
        {
            result_.emplace(std::move(result));
            ResultViewContext context;
            context.songTitle = L"CUT! into the FUTURE";
            context.songArtist = L"Konpaku Sariel";
            context.canRetry = context.canReplay = context.canExport = true;
            view_ = CreateResultView(*result_, visuals_, texts_, skin_, theme_, std::move(context));
            view_->Initialize(services);
            view_->SetVisible(true);
        }

        const Make make_;
        const std::filesystem::path out_;
        CaptureOutcome &outcome_;
        // The tool's own assets, fonts, theme, texts and skin, lent to the views; declared before them.
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        TextCatalog texts_{assets_};
        SkinSetSelection skin_{assets_};
        ScreenVisual2DManager visuals_;
        ScreenCanvasHandle canvas_;
        std::array<GameplayHpView, GaugeRows.size()> gauges_;
        // The lamps screen: the band picture and the moving lamps over nodes of the canvas.
        ImageLease band_;
        std::vector<RecordPerfectLamp> lamps_;
        // The result the view shows; the view borrows it.
        std::optional<TaikoPlayResult> result_;
        std::unique_ptr<IResultView> view_;
        const InputState input_;
        // Shared with the engine's writer thread (RenderContext::SaveImageFile).
        std::shared_ptr<const ImageFileSave> save_;
        bool settled_{};
    };

    struct HpScreen
    {
        std::string_view name;
        HpCaptureClient::Make make;
    };
    constexpr std::array<HpScreen, 6> HpScreens{{{"hp-gauge", &HpCaptureClient::MakeGauges},
                                                 {"hp-floating", &HpCaptureClient::MakeFloatingGauges},
                                                 {"hp-result", &HpCaptureClient::MakeFloatingResult},
                                                 {"hp-result-easy", &HpCaptureClient::MakeEasyResult},
                                                 {"hp-result-failed", &HpCaptureClient::MakeRanOutResult},
                                                 {"hp-lamps", &HpCaptureClient::MakeLamps}}};
} // namespace

std::unique_ptr<IGameClient> MakeHpCapture(const std::string_view screen, std::filesystem::path out, CaptureOutcome &outcome)
{
    const auto found = std::ranges::find(HpScreens, screen, &HpScreen::name);
    if (found == HpScreens.end())
        return nullptr;
    return std::make_unique<HpCaptureClient>(found->make, std::move(out), outcome);
}

#pragma once
#include "App/FileProgress.h"
#include "GameFlow/GameplayFeedback.h"
#include "GameFlow/PlayInputSource.h"
#include "GameplayJudgementView.h"
#include "GameplayProgressView.h"
#include "GameplayFailView.h"
#include "GameplayHpView.h"
#include "Presentation/Gameplay/GameplayStatisticsView.h"
#include "PhantomCore.h"
#include "Mode/PlayGameMode.h"
#include "Texts/TextCatalog.h"
#include "Presentation/Gameplay/GameplayGearView.h"
#include "Judgement/AccuracyScore.h"
#include <functional>
#include <array>
#include <optional>

// Composes the gameplay screen: background, the scroll gear (GameplayGearView) and HUD views.
// Each view owns its own nodes and state; the presenter places them and forwards
// session time, feedback and input. The Scene shows diagnostics on the shared
// screen error line, including BackgroundWarning.
class GameplayPresenter final
{
  public:
    // skin, fonts: the game client's, which outlive every Scene and the views they own.
    GameplayPresenter(PhantomCore::ScreenVisual2DManager &visuals, const TextCatalog &texts,
                      const SkinSetSelection &skin, const UiFonts &fonts)
        : screenVisuals_(visuals), texts_(texts), skin_(skin), fonts_(fonts), judgementView_(skin, fonts), failView_(visuals, skin),
          gear_(skin, fonts)
    {
    }
    void Initialize(const PhantomCore::EngineServices &services,
                    const PlaySession &session);
    // Leases the play screen's skin images on the first call and reports whether the renderer has read them all (the
    // loading bar counts them in the order asked). The leases stay until Shutdown, so the views made after it find
    // every image there and the first play frame reads no file. The chart's BG is the Scene's PlayBackground, which
    // the loading screen shows too.
    bool PrepareAssets();
    // Images read so far; nothing is known before the first PrepareAssets.
    [[nodiscard]] FileProgress PreparedImages() const noexcept
    {
        return {preparedImages_, preparingImages_.size()};
    }
    // Percent from the launch request, shared by every mode's lane key beam.
    void ConfigureKeyBeamOpacity(const int percent) noexcept
    {
        gear_.SetKeyBeamOpacity(static_cast<float>(percent) / 100.0F);
    }
    // Percent of the background's brightness (osu!'s background dim): 0 draws it black,
    // 100 as the image is. Applies at once when the play screen already exists.
    void ConfigureBackgroundBrightness(int percent);
    // The chart BG's authored centre offset in play units.
    void ConfigureBackground(double x, double y)
    {
        backgroundOffset_ = {static_cast<float>(x), static_cast<float>(y)};
    }
    // Shows the chart's BG: an image registered by the Scene's PlayBackground, with its drawable size, or an empty
    // one for the plain colour. Applies at once when the play screen already exists.
    void SetBackgroundImage(PhantomCore::ImageHandle image, std::optional<PhantomCore::Size> size);
    void SetVisible(bool visible)
    {
        static_cast<void>(canvasHandle_.SetVisible(visible));
    }
    // The song's progress at the top; a replay shows its own bar instead.
    void SetProgressVisible(bool visible)
    {
        progressView_.SetVisible(visible);
    }
    void AdvanceEffects(double delta)
    {
        gear_.AdvanceEffects(delta);
        judgementView_.Update(delta);
    }
    // The window changed size: lays the play screen out for its Canvas again.
    void OnResize();
    void Shutdown() noexcept;
    void ApplyFeedback(const GameplayFeedback &feedback);
    void ApplyFeedback(const GameplayNoteFeedback &feedback);
    // Drops the key beams, judgement words, hit lines, highlight and completion effects.
    void ApplyFeedback(GameplayVisualReset) noexcept;
    // automation: the session's effects, lent for this call.
    void UpdatePresentation(RhythmTime time, AutomationPlayback &automation);
    // The play's failure `seconds` after it failed (FAIL-01), over the play screen as it stood then; none of it without
    // seconds. The screen's picture is taken at the next UpdatePresentation, which shows that moment.
    void PresentFailure(std::optional<double> seconds);
    void UpdateHp(const GameplayHpState &state) { hpView_.Update(state); }
    // The first skin image that could not be read and why; it shows the Default Skin image or nothing.
    [[nodiscard]] const std::optional<std::string> &SkinWarning() const noexcept
    {
        return skinWarning_;
    }
    [[nodiscard]] RhythmTime InitialTimelineTime() const;
    void UpdateInputPresentation(const PlayKeyState &keys, const double deltaSeconds);

  private:
    PhantomCore::ImageHandle backgroundImage_{};
    std::optional<PhantomCore::Size> backgroundSize_; // None without an image.
    PhantomCore::Point backgroundOffset_{};
    float backgroundBrightness_{1.0F};
    void ApplyBackgroundBrightness();
    void UpdateBackgroundLayout();

    void CreatePresentation(PhantomCore::Visual2DCanvas &canvas);
    void UpdatePresentationLayout();
    void UpdateAccuracyPresentation();
#if defined(_DEBUG)
    void UpdateDebugPresentation(RhythmTime time);
#endif
    void PresentJudgementFeedback(const GameplayNoteFeedback &feedback);
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> screenVisuals_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    // The game client's; it outlives the presenter (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiFonts> fonts_;         // The same.
    // A skin image of the play screen, and the Default Skin image that replaces it after it could not be read.
    struct SkinImage
    {
        std::filesystem::path skin;
        std::optional<std::filesystem::path> fallback;
        // The lease of the file being read or read (the fallback's once that replaced the skin's); empty when
        // neither opened and the placeholder took the path.
        PhantomCore::ImageLease image;
    };
    // The play screen's skin images from the first PrepareAssets, the transparent image for a skin path whose
    // Default Skin image could not be read either, and the aliases that make skin paths register as a fallback (each
    // leases its target). Declared before canvasHandle_, so the Canvas goes first; Shutdown also ends them after it.
    std::vector<SkinImage> preparingImages_;
    PhantomCore::ImageLease placeholder_;
    std::vector<PhantomCore::ImageAliasLease> aliases_;
    PhantomCore::ScreenCanvasHandle canvasHandle_;
    // The Canvas of canvasHandle_ and this presenter's nodes, which it owns (its views' too): from Initialize until
    // Shutdown.
    struct Nodes
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas;
        // Black over the whole screen behind the chart BG, shown where the BG's offset moves it away.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> backdrop;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> background;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> accuracyIndicator;
        // Debug builds only; null in Release.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> noteDebugLabel;
    };
    // Also makes the progress and HP views, which stand between these nodes.
    [[nodiscard]] Nodes CreateNodes(PhantomCore::Visual2DCanvas &canvas);
    std::optional<Nodes> nodes_;
    // The session controller's, which outlives this view: RhythmTestScene declares controller_ before view_
    // and shuts view_ down first.
    // style-allow(raw-pointer-member): domain type: no anchor
    const PlaySession *session_{};
    // The views lease the images their nodes draw and keep the leases past their Shutdown, because Shutdown removes
    // the Canvas after theirs; the leases end with the view or are replaced by its next Initialize.
    GameplayJudgementView judgementView_;
    GameplayProgressView progressView_;
    GameplayHpView hpView_;
    // The play's failure, on a Canvas of its own above this one.
    GameplayFailView failView_;
    GameplayStatisticsView statisticsView_;
    GameplayGearView gear_;
    // Leases the file the image shows now (the skin's, or the Default Skin's once that replaced it). A file that
    // cannot be opened is replaced at once, so the image leaves with a lease being read or with the placeholder.
    void ReadSkinImage(SkinImage &image);
    // Notes the failure of the file the image was reading; true when the Default Skin's file is to be read next,
    // false when the placeholder took the path.
    [[nodiscard]] bool ReplaceSkinImage(SkinImage &image, const std::string &error);
    // Makes the skin path register as the fallback while this play screen lives.
    void Alias(const std::filesystem::path &skin, const PhantomCore::ImageLease &fallback);
    std::size_t preparedImages_{};
    std::optional<std::string> skinWarning_;
    // The accuracy the accuracy label shows; empty while it shows EmptyAccuracyText, as it does when created.
    std::optional<AccuracyScore> shownAccuracy_;
};

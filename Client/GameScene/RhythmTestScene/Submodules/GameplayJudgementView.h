#pragma once

#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "Note/Submodules/NoteTypes.h"
#include "Texts/TextCatalog.h"
#include <array>
#include <cstdint>
#include <optional>
#include <string>

// Owns the timing-guide and judgement-overlay presentation state. Canvas owns
// the nodes; Shutdown must run before Canvas destruction. No gameplay mutation.
class GameplayJudgementView final
{
  public:
    // skin, fonts: the game client's, which outlive every Scene and the views they own.
    GameplayJudgementView(const SkinSetSelection &skin, const UiFonts &fonts) noexcept : skin_(skin), fonts_(fonts)
    {
    }
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, PhantomCore::Visual2DCanvas &canvas,
                    PhantomCore::Visual2DNode &judgementCircle, const AccuracyRange &baseRange,
                    const TextCatalog &texts);
    void OnResize(float logicalWidth);
    // Centres the guide horizontally on the screen (zero at Canvas x 0) below the gear.
    void SetGuidePlacement(float gearBottom);
    void Present(const NoteEvent &event);
    // Shows a finished long note's processing grade (Max..Good) or Miss.
    void PresentCompletion(JudgementGrade grade);
    void Update(double deltaSeconds);
    void Reset() noexcept;
    void Shutdown() noexcept;

  private:
    static constexpr double FeedbackSeconds = 0.2;
    // One translucent vertical line per timed hit, coloured by its judgement.
    struct HitLine
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> node;
        PhantomCore::Color color{};
        RhythmDuration error{};
        std::uint64_t order{};
        double age{};
        // Set while a displaced line fades out early.
        struct QuickFade
        {
            double age{};
            float from{}; // alpha at the moment the early fade began
        };
        std::optional<QuickFade> quickFade;
        bool alive{};
    };
    void CreateTimingGuide(PhantomCore::Visual2DNode &root, const TextCatalog &texts);
    void CreateTimingPanel();
    void CreateTimingBands();
    void CreateTimingCaptions(const TextCatalog &texts);
    void CreateAverageError(const TextCatalog &texts);
    void CreateHitLines();
    void LayoutTimingPanel(float halfWidth);
    void CreateJudgementImages(PhantomCore::ScreenVisual2DManager &visuals,
                               PhantomCore::Visual2DNode &judgementCircle);
    void AddHitLine(RhythmDuration error, PhantomCore::Color color);
    void RetireOldestLiveLine();
    [[nodiscard]] HitLine &FreeOrOldestLine();
    void PositionLine(HitLine &);
    void AnimateLine(HitLine &, double delta);
    // The tab under the panel shows the mean signed error of the hit lines drawn
    // right now (lines being pushed out early are no longer counted).
    void RefreshAverageError();
    void ShowImage(std::size_t);

    std::array<RhythmDuration, AccuracyRange::BandCount> halfWindows_{};
    RhythmDuration displayHalfWindow_{};
    float pixelsPerMicrosecond_{};
    // The game client's; it outlives the view (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiFonts> fonts_;         // The same.
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> guide_;
    // Hud.TimingPanel cut into left wing, filler, centre (with the tab),
    // filler and right wing; only the fillers stretch with the guide width.
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 5> panelPieces_{};
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> margin_;
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, AccuracyRange::BandCount> bands_{};
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 2> labels_{};
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> averageValue_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> averageUnit_;
    std::wstring averageEmpty_;
    // Shown mean in tenths of a millisecond; empty while no hit line is drawn.
    std::optional<std::int64_t> shownAverage_;
    // Reused pool: at most 50 lines live at once, plus slots for displaced
    // lines that are still fading out. No per-hit node or image is created.
    std::array<HitLine, 64> hitLines_{};
    std::uint64_t nextLineOrder_{};
    // MAX..POOR, then the BAD-recovery words for MAX..GOOD.
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 11> judgementImages_{};
    // The images of the timing panel and of judgementImages_; Shutdown keeps them (see GameplayPresenter).
    PhantomCore::ImageLease timingPanelImage_;
    std::array<PhantomCore::ImageLease, 11> judgementLeases_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> activeJudgement_;
    double judgementElapsedSeconds_{FeedbackSeconds};
};

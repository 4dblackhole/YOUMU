#pragma once
#include "App/SkinSetSelection.h"
#include "GameFlow/GameplayFeedback.h"
#include "GameFlow/PlayInputSource.h"
#include "GameplayHighlightView.h"
#include "GameplayInputView.h"
#include "GameplayNoteView.h"
#include "GameplayStatisticsView.h"
#include "PhantomCore.h"
#include "Presentation/LaneKeyBeam.h"
#include "Presentation/UiFonts.h"
#include "Texts/TextCatalog.h"
#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

// The play screen's scroll gear: the cobalt band, the input panel with its keys and combo, the lane with its tiles,
// key beam, judgement circle, Highlight and notes. The play screen and the editor's Preview show the same one; each
// places it in a 720-high play screen space (centre origin, +Y up) of its own and gives it a session to show.
// Score, accuracy, HP, progress and judgement words are the play screen's, not the gear's.
class GameplayGearView final
{
  public:
    // skin, fonts: the game client's, which outlive every Scene and the views they own.
    GameplayGearView(const SkinSetSelection &skin, const UiFonts &fonts) noexcept
        : skin_(skin), fonts_(fonts), noteView_(skin, fonts)
    {
    }
    GameplayGearView(const GameplayGearView &) = delete;
    GameplayGearView &operator=(const GameplayGearView &) = delete;

    // Skin images the gear draws; a screen prepares them before Initialize.
    static void AppendImagePaths(const SkinSetSelection &skin, std::vector<std::filesystem::path> &paths);
    // Whether Initialize can lay the gear out: every image it draws leases (LeaseSkinImage) with a size. A screen that
    // does not prepare them as play does keeps `held` until the gear goes, so Initialize finds them leased; the first
    // image without a size is named in `missing`.
    [[nodiscard]] static bool LeaseImages(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                                          std::vector<PhantomCore::ImageLease> &held,
                                          std::optional<std::filesystem::path> &missing);

    // screen: the play screen space's root on canvas; both outlive the gear's use of them (Shutdown first). The gear
    // makes its nodes under screen, the focus art and hit badges at screen's level. texts is read only here.
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, const TextCatalog &texts,
                    PhantomCore::Visual2DCanvas &canvas, PhantomCore::Visual2DNode &screen);
    // Shows `session`, which outlives its use here (until the next Bind or Shutdown).
    void Bind(const PlaySession &session);
    // Shows no session: an empty lane and no combo change.
    void Unbind() noexcept;
    // Lays the gear out across a screen of this logical width; pixelScale: device pixels of one logical unit.
    void SetLayout(float screenWidth, float pixelScale);
    // Logical height of the gear's band, its border included.
    [[nodiscard]] float BandHeight() const noexcept;
    [[nodiscard]] PhantomCore::Size InputPanelSize() const noexcept { return inputPanelSize_; }
    // The judgement circle, which the play screen's judgement words and timing guide stand on.
    [[nodiscard]] PhantomCore::Visual2DNode &JudgementCircle() const noexcept { return *nodes_->judgementCircle; }

    // The player's key beam opacity (0..1).
    void SetKeyBeamOpacity(float opacity) noexcept { keyBeam_.SetOpacity(opacity); }
    void AdvanceEffects(double deltaSeconds)
    {
        if (nodes_)
            keyBeam_.Update(deltaSeconds);
    }
    // One judged step: the key beam of a pressed key, and the completion effect of a finished focus note.
    void ApplyFeedback(const GameplayNoteFeedback &feedback);
    // Drops the key beam, Highlight and completion effects (Retry, seeks).
    void Reset() noexcept;
    // automation: the bound session's effects, lent for this call.
    void Update(RhythmTime time, AutomationPlayback &automation);
    void UpdateInput(const PlayKeyState &keys, double deltaSeconds);
    [[nodiscard]] RhythmTime InitialTimelineTime() const { return noteView_.InitialTimelineTime(); }
    // Removes the gear's nodes from the Canvas, then ends the images they drew.
    void Shutdown() noexcept;

  private:
    void UpdateLaneTiles(float laneLength);

    PhantomCore::Borrowed<const SkinSetSelection> skin_; // The game client's (see the constructor).
    PhantomCore::Borrowed<const UiFonts> fonts_;         // The same.
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    // style-allow(raw-pointer-member): domain type: no anchor
    const PlaySession *session_{}; // See Bind.
    struct Images
    {
        PhantomCore::ImageLease band, inputPanel, laneLight, judgementCircle, lane;
    };
    Images images_;
    // Nodes of canvas_ under the screen root, from Initialize until Shutdown removes root.
    struct Nodes
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> root, border, lane, inputRoot, inputPanel, judgementCircle;
        std::vector<std::reference_wrapper<PhantomCore::Visual2DNode>> laneTiles;
    };
    std::optional<Nodes> nodes_;
    LaneKeyBeam keyBeam_;
    GameplayNoteView noteView_;
    GameplayHighlightView highlightView_;
    GameplayInputView inputView_;
    GameplayComboView comboView_;
    float laneWidth_{152.0F};
    float laneTileLength_{42.0F};
    float judgementLocalY_{76.0F};
    PhantomCore::Size inputPanelSize_{152.0F, 152.0F};
};

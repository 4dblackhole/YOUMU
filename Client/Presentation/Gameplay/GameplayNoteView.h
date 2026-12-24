#pragma once

#include "GameFlow/GameplayFeedback.h"
#include "GameplayNoteVisibility.h"
#include "Mode/Submodules/AutomationPlayback.h"
#include "NoteLooks/NoteParts.h"
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"

#include <filesystem>
#include <map>
#include <unordered_map>
#include <vector>

// Owns the notes, long-note parts, ticks, measure lines and focus-note effects
// of one lane. Nodes live under a child of the borrowed lane root, or on the
// play screen's root for HUD-level focus effects.
// The lane's local +Y axis is the future-note direction; the gear rotates
// the lane root for a mode's screen orientation.
class GameplayNoteView final
{
  public:
    // skin, fonts: the game client's, which outlive every Scene and the views they own.
    GameplayNoteView(const SkinSetSelection &skin, const UiFonts &fonts) noexcept : skin_(skin), fonts_(fonts)
    {
    }
    // Skin images every note visual may use; the Scene prepares them first.
    static void AppendImagePaths(const SkinSetSelection &skin, std::vector<std::filesystem::path> &paths);

    // canvas: the Canvas the nodes are on, which removes the ones this view lets go of. hudRoot: the play screen's
    // root (1280x720 logical, centre origin) for the focus art and the hit badges. laneRoot: the lane the notes run
    // along. All of them outlive the view's use of them.
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, PhantomCore::Visual2DCanvas &canvas,
                    PhantomCore::Visual2DNode &hudRoot, PhantomCore::Visual2DNode &laneRoot);
    // Shows the notes of `session`, which outlives its use here (until the next Bind or Shutdown). A later Bind lets
    // go of the earlier session's note nodes first.
    void Bind(const PlaySession &session);
    // Shows no session: lets go of the bound one's note nodes.
    void Unbind() noexcept;
    // Lane width and judgement position in lane-local pixels; the lane's bounds in the HUD root's space, which the
    // roll badge follows; device pixels of one logical unit, which thins ticks. The lane root's current height is
    // the visible travel length.
    void SetLaneLayout(float laneWidth, float judgementLocalY, PhantomCore::Rect laneOnHud, float pixelScale);
    void ApplyFeedback(const GameplayNoteFeedback &feedback);
    void ClearCompletionEffects() noexcept { completionEffects_.clear(); }
    // automation: the session's effects, lent for this call.
    void Update(RhythmTime time, AutomationPlayback &automation);
    [[nodiscard]] RhythmTime InitialTimelineTime() const;
    void Shutdown() noexcept;

  private:
    // Creates the note's nodes in the look of its NoteVisualKind (NoteLooks).
    void CreateNoteVisual(const INote &note);
    // Shows the note's head in the look of kind, in the nodes it has.
    void ShowNoteLook(NoteVisualLayers &layers, NoteVisualKind kind);
    void ResolveNoteArt(const PhantomCore::ScreenVisual2DManager &visuals);
    PhantomCore::ImageHandle NoteImage(std::wstring_view file);
    void UpdateTravelLayout();
    void UpdateMeasureLines(RhythmTime time, bool enabled);
    void UpdateNote(const INote &model, RhythmTime time, int zIndex, bool &focusClaimed);
    void UpdateLongNoteParts(NoteVisualLayers &layers, const NotePresentationInfo &presentation, RhythmTime time,
                             RhythmTime anchor, float localY, float speed, std::size_t processedTicks);
    void UpdateTickVisuals(NoteVisualLayers &layers, const NotePresentationInfo &presentation, RhythmTime time,
                           RhythmTime anchor, std::size_t processedTicks);
    [[nodiscard]] float TravelPixelsAt(RhythmTime target, RhythmTime current, float multiplier = 1) const;
    [[nodiscard]] PhantomCore::Point LaneObjectPosition(RhythmTime target, RhythmTime current,
                                                        float multiplier) const;
    void HideTransientNoteVisuals();
    void RemoveUnusedNoteVisuals();
    // Removes every note's nodes, which this view no longer shows.
    void RemoveNoteVisuals() noexcept;
    // Forgets a note's visual and removes its nodes from the Canvas: the HUD nodes first, then its lane subtree.
    // Returns the entry after it.
    std::unordered_map<NoteId, NoteVisualLayers>::iterator RemoveNoteVisual(
        std::unordered_map<NoteId, NoteVisualLayers>::iterator note) noexcept;
    // focus: the badge under a balloon/DengDeng processing art; otherwise the roll badge on the lane.
    void PresentHitCounter(NoteVisualLayers &layers, const NoteProgress &progress, bool focus);
    void PresentFocusArt(PhantomCore::Visual2DNode &node, const NoteVisualLayers &layers, const IFocusNoteLook &focus,
                         float scale, RhythmTime time, float alpha);
    void PresentFocusNoteProcessing(NoteVisualLayers &layers, const IFocusNoteLook &focus, const NoteProgress &progress,
                                    RhythmTime time);
    void PresentCompletionEffect(RhythmTime time);

    // The game client's; it outlives the view (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiFonts> fonts_;         // The same.
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> hudRoot_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> laneRoot_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> noteRoot_;
    // The bound session's owner's; it shuts this view down or binds another before the session ends.
    // style-allow(raw-pointer-member): domain type: no anchor
    const PlaySession *session_{};
    std::unordered_map<NoteId, NoteVisualLayers> noteVisuals_;
    GameplayNoteVisibility visibility_;
    // The note images by skin file name. Shutdown keeps them (see GameplayPresenter); Initialize starts again.
    std::map<std::wstring, PhantomCore::ImageLease, std::less<>> noteImages_;
    NoteArt art_;
    std::vector<NoteId> presentedNoteIds_;
    std::uint64_t presentationGeneration_{};
    std::unordered_map<NoteId, RhythmTime> completionEffects_;
    std::vector<TimedVisual> measureLineVisuals_;
    float largestHeadRadius_{};
    float laneWidth_{152.0F};
    float judgementLocalY_{76.0F};
    PhantomCore::Rect laneOnHud_{};
    float pixelScale_{1.0F};
    float noteTravelDistance_{1.0F};
    float pixelsPerWholeNote_{1.0F};
    // #OverallSpeed now, read from the automation at each Update: it scales every distance on the lane at once.
    double overallSpeed_{1};
};

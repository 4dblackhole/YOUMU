#pragma once

#include "GameFlow/GameplayFeedback.h"
#include "GameplayNoteVisibility.h"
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
// Canvas root for HUD-level focus effects, and are released by that Canvas.
// The lane's local +Y axis is the future-note direction; the presenter rotates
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

    void Attach(PhantomCore::Visual2DCanvas &canvas, PhantomCore::Visual2DNode &laneRoot);
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, const PlaySession &session);
    // Lane width and judgement position in lane-local pixels. The lane root's
    // current height is the visible travel length.
    void SetLaneLayout(float laneWidth, float judgementLocalY);
    void ApplyFeedback(const GameplayNoteFeedback &feedback);
    void ClearCompletionEffects() noexcept { completionEffects_.clear(); }
    void Update(RhythmTime time);
    [[nodiscard]] RhythmTime InitialTimelineTime() const;
    void Shutdown() noexcept;

  private:
    // Creates the note's nodes in the look of its NoteVisualKind (NoteLooks).
    void CreateNoteVisual(const INote &note);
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
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> laneRoot_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> noteRoot_;
    // The session controller's; GameplayPresenter shuts this view down before the session ends.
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
    float noteTravelDistance_{1.0F};
    float pixelsPerWholeNote_{1.0F};
};

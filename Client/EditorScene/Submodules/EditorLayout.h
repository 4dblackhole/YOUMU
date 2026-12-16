#pragma once
#include "App/EditorLayoutSettings.h"
#include "PhantomCore.h"
#include "Presentation/UiCanvas.h"
#include <algorithm>
#include <array>
#include <cstddef>

// Chart editor arrangement (UI-02). Coordinates are logical pixels of the
// 720-high frame, measured from its top-left corner. The frame keeps the 16:9
// arrangement on narrower screens (scaled between letterbox bands) and widens
// the time axis up to 32:9.
namespace editor_layout
{
    inline constexpr float Height = ui_canvas::ReferenceSize.height, BaseWidth = ui_canvas::ReferenceSize.width,
                           MaximumWidth = ui_canvas::MaximumWidth;
    // Top bar: the menus, the tabs TabsGap after them, the document's names, the mode badge.
    inline constexpr float MenuHeight = 36, TabsGap = 20, TabGap = 20, DocumentGap = 24;
    // From the bottom: the footer (Back, the status line, Save) and the transport row above it; the body is the rest.
    inline constexpr float FooterHeight = 44, BackWidth = 140, SaveWidth = 160, StatusLeft = 8, StatusRight = 16;
    inline constexpr float TransportHeight = 32, TransportTop = Height - FooterHeight - TransportHeight;
    inline constexpr float BodyTop = MenuHeight, BodyBottom = TransportTop, BodyHeight = BodyBottom - BodyTop;

    // Transport: the view tabs, play and the two jumps, the time, the rate, the metronome, the timeline, the length.
    // The view tabs take ViewsWidth, or more when their captions need it.
    inline constexpr float ViewsWidth = 168, ViewTabsLeft = 16, ViewTabGap = 16;
    inline constexpr float PlaySize = 28, TimeWidth = 88, ControlHeight = 24, ControlGap = 8, TransportGap = 16;
    inline constexpr float RateStepWidth = 24, RateValueWidth = 52;
    inline constexpr float TimelineHeight = 24, MinimumTimeline = 40, LengthWidth = 64;

    // Compose. A divider splits the body: over it the tools, Preview and the Inspector, under it the heads, the time
    // axis (ruler, lane and the chosen effect row's graph) and the chosen row's list. Score folds Preview: the
    // Inspector stands under the tools and the score takes the rest.
    inline constexpr float SideWidth = 288, SidePadding = 8, ScoreToolsHeight = 248;
    // The score's strip at its right: the scroll rail over the two zoom buttons, as tall as it is wide.
    inline constexpr float ScoreStripWidth = 24;
    inline constexpr float PreviewMaximumWidth = 704;
    // The tools: two button strips down the left edge (the sides Q and W, then the chosen side's tools 1..5), and
    // beside them the options column: the mode's tool name and variant row over the Beat rows, Line break and the
    // selection.
    inline constexpr float StageStripWidth = 44, ToolStripWidth = 52, ToolButtonHeight = 44;
    inline constexpr float ToolOptionsX = StageStripWidth + ToolStripWidth + SidePadding;
    inline constexpr float ToolOptionsWidth = SideWidth - ToolOptionsX - SidePadding;
    inline constexpr float ToolNameHeight = 20, ToolVariantHeight = 32;
    inline constexpr float ToolVariantTop = SidePadding + ToolNameHeight + SidePadding;
    inline constexpr float BeatTop = ToolVariantTop + ToolVariantHeight + SidePadding;
    inline constexpr float HeadWidth = 184, RulerHeight = 20, LaneHeight = 96, StripHeight = 12;
    inline constexpr float SplitHit = 4, SplitGripWidth = 80, SplitGripHeight = 4;
    // An effect row's head starts with the grip that moves the row.
    inline constexpr float HeadGripWidth = 16;
    // A press that moves this far is a drag (the score's Alt+drag, an effect row's grip), as the selection drag counts
    // it.
    inline constexpr float DragThreshold = 4;
    // The lane from its top: the long notes' captions, the notes, the music's waveform.
    inline constexpr float LaneCaptionHeight = 14, LaneWaveHeight = 20;
    inline constexpr float LaneNotesHeight = LaneHeight - LaneCaptionHeight - LaneWaveHeight;
    // The game's big note, 192 pixels, fills the notes' height.
    inline constexpr float LaneScale = LaneNotesHeight / 192.0F;
    inline constexpr float JudgeOffset = LaneHeight * .62F;
    // The effect rows' heads share the height under the lane.
    inline constexpr float MinimumEffectRow = 16, MaximumEffectRow = 22;
    inline constexpr float ListHeaderHeight = 20, ListRowHeight = 20;

    // What the Inspector edits: the notes, or the changes of one effect row.
    enum class Channel
    {
        Notes,
        Timing,
        ScrollSpeed,
        Volume,
        AudioEffects,
        HitSounds,
        Zones,
    };
    inline constexpr std::array EffectRows{Channel::Timing,       Channel::ScrollSpeed, Channel::Volume,
                                           Channel::AudioEffects, Channel::HitSounds,   Channel::Zones};

    // The places of Compose in frame coordinates. A view that does not show a place leaves it empty.
    struct ComposePlaces
    {
        PhantomCore::Rect tools, inspector;
        // Realtime: Preview's column and the 16:9 picture centred in it; the heads' column beside the ruler, the lane
        // and the effect rows; under the lane the strip of every row's changes, then the graph and the list beside it.
        PhantomCore::Rect previewColumn, preview, heads, ruler, lane, strip, graph, list;
        // Score: the score and the strip at its right.
        PhantomCore::Rect score, scoreStrip;
        // Realtime: the divider under Tools, Preview and the Inspector. A press SplitHit above or below its line takes
        // it; its grip lies in the middle.
        PhantomCore::Rect split, splitGrip;
        [[nodiscard]] constexpr PhantomCore::Rect LaneNotes() const noexcept
        {
            return {lane.x, lane.y + LaneCaptionHeight, lane.width, LaneNotesHeight};
        }
        [[nodiscard]] constexpr PhantomCore::Rect LaneWave() const noexcept
        {
            return {lane.x, lane.y + LaneHeight - LaneWaveHeight, lane.width, LaneWaveHeight};
        }
        // The ruler, the lane, the strip and the graph: everything on the time axis.
        [[nodiscard]] constexpr PhantomCore::Rect TimeAxis() const noexcept
        {
            return {ruler.x, ruler.y, ruler.width, graph.y + graph.height - ruler.y};
        }
        // Effect row index's head, from the top.
        [[nodiscard]] constexpr PhantomCore::Rect EffectHead(const std::size_t index) const noexcept
        {
            // Beside the strip and the graph.
            const float rows = graph.y + graph.height - strip.y;
            const float height =
                std::clamp(rows / static_cast<float>(EffectRows.size()), MinimumEffectRow, MaximumEffectRow);
            return {heads.x, strip.y + height * static_cast<float>(index), heads.width, height};
        }
    };
    [[nodiscard]] constexpr ComposePlaces RealtimePlaces(const float width, const float splitHeight) noexcept
    {
        ComposePlaces at;
        const float split = BodyTop + splitHeight, right = width - SideWidth;
        at.tools = {0, BodyTop, SideWidth, splitHeight};
        at.inspector = {right, BodyTop, SideWidth, splitHeight};
        at.previewColumn = {SideWidth, BodyTop, right - SideWidth, splitHeight};
        const auto picture = static_cast<float>(static_cast<int>(splitHeight * 16 / 9 + .5F));
        const float previewWidth = std::min(picture, PreviewMaximumWidth);
        at.preview = {at.previewColumn.x + (at.previewColumn.width - previewWidth) * .5F, BodyTop, previewWidth,
                      splitHeight};
        at.heads = {0, split, HeadWidth, BodyBottom - split};
        at.ruler = {HeadWidth, split, width - HeadWidth, RulerHeight};
        at.lane = {HeadWidth, split + RulerHeight, width - HeadWidth, LaneHeight};
        at.strip = {HeadWidth, at.lane.y + LaneHeight, width - HeadWidth, StripHeight};
        const float effects = at.strip.y + StripHeight;
        at.graph = {HeadWidth, effects, right - HeadWidth, BodyBottom - effects};
        at.list = {right, effects, SideWidth, BodyBottom - effects};
        at.split = {0, split - SplitHit, width, SplitHit * 2};
        at.splitGrip = {(width - SplitGripWidth) * .5F, split - SplitGripHeight * .5F, SplitGripWidth, SplitGripHeight};
        return at;
    }
    // The divider's height after a drag: the height at the press moved by the pointer's travel down (logical pixels),
    // on the 8-pixel steps between the minimum and the maximum.
    [[nodiscard]] constexpr int DraggedSplitHeight(const int pressed, const float travel) noexcept
    {
        const float moved = static_cast<float>(pressed) + travel;
        return FitEditorSplitHeight(static_cast<int>(moved >= 0 ? moved + .5F : moved - .5F));
    }
    [[nodiscard]] constexpr ComposePlaces ScorePlaces(const float width) noexcept
    {
        ComposePlaces at;
        at.tools = {0, BodyTop, SideWidth, ScoreToolsHeight};
        at.inspector = {0, BodyTop + ScoreToolsHeight, SideWidth, BodyHeight - ScoreToolsHeight};
        at.score = {SideWidth, BodyTop, width - SideWidth - ScoreStripWidth, BodyHeight};
        at.scoreStrip = {width - ScoreStripWidth, BodyTop, ScoreStripWidth, BodyHeight};
        return at;
    }

    // The whole rows a list of this height shows under its title.
    [[nodiscard]] constexpr std::size_t VisibleListRows(const float listHeight) noexcept
    {
        return static_cast<std::size_t>(std::max(0.0F, (listHeight - ListHeaderHeight) / ListRowHeight));
    }

    struct Frame
    {
        float width{BaseWidth};
        float scale{1};
    };
    // A screen narrower than 16:9 scales the 16:9 frame; a wider one widens it up to 32:9.
    [[nodiscard]] constexpr Frame CalculateFrame(float logicalWidth) noexcept
    {
        if (logicalWidth < BaseWidth)
            return {BaseWidth, std::max(.001F, logicalWidth / BaseWidth)};
        return {std::min(logicalWidth, MaximumWidth), 1};
    }
} // namespace editor_layout

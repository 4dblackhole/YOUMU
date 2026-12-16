#pragma once
#include "EditorAction.h"
#include "EditorForm.h"
#include "EditorRevisions.h"
#include "EditorWorkspace.h"
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include "Texts/TextCatalog.h"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// What the transport's buttons run when they need the view (the rate's Shift); the shell hands them on from the view.
struct EditorTransportCommands
{
    EditorAction playPause, slower, faster, resetRate;
};

// The row over the footer, the same in every tab: the Compose view tabs, play, the jumps to the first and the last
// note, the time field, the playback rate, the metronome, the timeline and the length. Engine controls on one node of
// the editor's Canvas; each part changes its nodes only when its own numbers, the texts or the frame changed.
class EditorTransport final
{
  public:
    // A part of the row and the numbers it shows.
    enum class Part : std::uint8_t
    {
        Views,    // The view tabs (Compose's; off in the other tabs) and every place in the row: Layout.
        Controls, // Play or pause, the rate, the metronome, whether the time field takes typing: Transport.
        Time,     // The time field and the timeline's thumb: Time, Transport, Document, Timeline (the range moved).
        Range,    // The timeline's range and the length: Document, Timeline.
        Count,
    };

    // theme: the game client's (through the shell) or a test's; it outlives the row.
    explicit EditorTransport(const UiTheme &theme) noexcept;
    EditorTransport(const EditorTransport &) = delete;
    EditorTransport &operator=(const EditorTransport &) = delete;

    // frame (the editor's centred node) and texts outlive the row until Shutdown.
    void Initialize(PhantomCore::Visual2DNode &frame, TextCatalog &texts, EditorTransportCommands commands);
    // Removes the row's nodes.
    void Shutdown() noexcept;
    void Resize(float frameWidth);
    // The theme's looks into the row's nodes; every part shows again.
    void Restyle();
    void Refresh(const EditorWorkspace &state);
    [[nodiscard]] std::size_t Redraws(const Part part) const noexcept { return watches_.Redraws(part); }

    [[nodiscard]] EditorForm::Answer Handle(const PhantomCore::Action &action, const EditorActionContext &context);
    // Commits the time field when the focus left it; why a commit refused.
    [[nodiscard]] std::optional<EditorMessage> Update(const EditorActionContext &context);
    [[nodiscard]] bool Editing() const;
    [[nodiscard]] bool Contains(const PhantomCore::Visual2DNode &node) const noexcept;
    struct Controls
    {
        EditorForm::Id views, play, first, last, slower, rate, faster, time, metronome;
    };
    // The node of one of the row's controls and the timeline's, for tests that read and press them.
    [[nodiscard]] PhantomCore::Visual2DNode *Node(EditorForm::Id Controls::*control) const noexcept;
    [[nodiscard]] PhantomCore::Visual2DNode *Timeline() const noexcept { return timeline_.Get(); }

  private:
    [[nodiscard]] std::vector<PhantomCore::Tab> ViewTabs(bool enabled) const;
    void Declare(EditorTransportCommands commands);
    void ShowViews(const EditorWorkspace &state);
    void ShowControls(const EditorWorkspace &state);
    void ShowTime(const EditorWorkspace &state);
    void ShowRange(const EditorWorkspace &state);
    void ShowMarks(const EditorWorkspace &state);
    // Every control of the row, from its left end; the timeline takes what the others leave.
    void Place(float viewTabsWidth);
    void SeekTimeline(const PhantomCore::Action &action, const EditorActionContext &context) const;

    PhantomCore::Borrowed<const UiTheme> theme_;
    // Between Initialize and Shutdown: the game's texts, which outlive every scene.
    PhantomCore::Borrowed<TextCatalog> texts_;
    // Nodes under the frame node, owned by the Canvas; Shutdown removes them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> frame_, row_, topRule_, bottomRule_, viewsRule_, rateFrame_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> timeline_, length_; // Under row_.
    // Over the timeline: every change of the chart as a tick of its kind's colour, and where Highlight is on as a band
    // (EditorChangeMarks). It takes no press. Under row_.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> marks_;
    // The row's controls under row_, from Initialize until Shutdown.
    std::optional<EditorForm> form_;
    Controls controls_{};
    float width_{};
    // The timeline's range as it was shown last.
    std::pair<double, double> range_{0, 1};
    EditorPartWatches<Part> watches_;
};

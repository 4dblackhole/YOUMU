#pragma once
#include "GameFlow/ChartLoadJob.h"
#include "GameFlow/GameplayFeedback.h"
#include "GameFlow/PlayInputSource.h"
#include "Mode/Replay/ReplayPlayback.h"
#include "Mode/Submodules/AutomationPlayback.h"
#include "Mode/Submodules/PlaySession.h"
#include "Modes/IEditorContext.h"
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>

// What Preview plays: a play session of the document as the game makes it (IPlayGameMode::CreateSession) and the
// mode's own perfect play on it (OpenAutoPlay), stepped to the editor's time like a replay. The play screen's gear
// draws that session, so every note looks and counts as in play.
//
// A changed document is compiled again on the chart workers, off the frame. Edits that come one after another (a drag,
// held keys, a long note being placed) wait until none came for QuietTime, so one compile follows the last of them.
// The play shown stays until the new one is ready. With Live off, edits compile nothing; turning it on compiles once.
// Only the Compose tab's Preview view watches (EditorComposeTab::Advance): edits in Realtime and Score compile nothing
// until Preview shows again.
class EditorPreviewPlay final
{
  public:
    // How long the document must stay as it is before a changed one is compiled.
    static constexpr std::chrono::milliseconds QuietTime{120};
    using Clock = std::chrono::steady_clock;

    // workers: the game client's, which outlive the editor.
    explicit EditorPreviewPlay(ChartLoadWorkers &workers) noexcept : workers_(workers) {}
    EditorPreviewPlay(const EditorPreviewPlay &) = delete;
    EditorPreviewPlay &operator=(const EditorPreviewPlay &) = delete;

    // Whether edits compile the play again (the Preview switch). Turning it on compiles the document as it is then,
    // at the next Watch, without waiting for QuietTime.
    void SetLive(bool live) noexcept;
    [[nodiscard]] bool Live() const noexcept { return live_; }
    // The document now. Starts a compile on the workers when it differs from the one shown, no compile runs and it
    // has stayed as it is for QuietTime; the first document compiles at once.
    // mode: the play mode's id (IEditorMode::Id).
    void Watch(const IEditorContext &state, std::string_view mode, Clock::time_point now);
    // Takes a finished compile. True when Session() changed: whoever shows the old session binds the new one (or
    // none) before the next MoveTo, which ends the old one.
    [[nodiscard]] bool Collect();
    // The session shown; none before the first compile or when the mode cannot play the document.
    [[nodiscard]] const PlaySession *Session() const noexcept { return play_ ? play_->session.get() : nullptr; }
    // The shown session's effects; none with no session. The screen borrows it while it draws.
    [[nodiscard]] AutomationPlayback *Automation() noexcept
    {
        return play_ && play_->automation ? &*play_->automation : nullptr;
    }

    // Puts the session at `time`. While playing forward each step between the last time and this one is handed to
    // `feedback` in order (key beams, completion effects); otherwise the session jumps there without them and the
    // result is true (the screen drops its transient effects).
    bool MoveTo(RhythmTime time, bool playing, const std::function<void(const GameplayNoteFeedback &)> &feedback);
    // The keys held at the time MoveTo reached, and the ones pressed by its last call.
    [[nodiscard]] const PlayKeyState &Keys() const noexcept { return keys_; }

    // Compiles started so far (tests and the stress route).
    [[nodiscard]] std::size_t Compiles() const noexcept { return compiles_; }
    [[nodiscard]] bool Compiling() const noexcept { return job_.Busy(); }
    // Drops the play and any compile in flight.
    void Reset() noexcept;

  private:
    struct Play
    {
        std::unique_ptr<PlaySession> session;
        std::optional<AutomationPlayback> automation; // Borrows session; made when Collect takes the play.
        std::optional<ReplayPlayback> playback; // None when the mode cannot play the document itself.
        std::optional<RhythmTime> time;         // Where MoveTo left the session.
    };
    // A compile's result; empty Play when the document has no session (an unknown mode).
    using Compiled = std::optional<Play>;
    void Start(const IEditorContext &state, std::string_view mode);

    ChartLoadWorkers &workers_; // style-allow(reference-member): ClientLogic: no engine dependency
    ChartLoadJob<Compiled> job_;
    std::optional<Play> play_;
    std::optional<Play> retired_; // The play Collect replaced, until the next MoveTo.
    // The document the shown play (or the compile in flight) was made from, and the one watched last and when it
    // changed.
    std::optional<EditorDocumentKey> compiled_;
    std::optional<EditorDocumentKey> watched_;
    Clock::time_point changedAt_{};
    PlayKeyState keys_;
    std::size_t compiles_{};
    bool live_{true};
    bool forced_{};
};

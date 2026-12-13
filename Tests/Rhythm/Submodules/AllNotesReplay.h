#pragma once
#include "Mode/Replay/AttemptLog.h"
#include "TestSupport.h"
#include <set>

namespace tests
{
    // The mode's own perfect play (IPlayGameMode::CreateAutoPlay) given to a session as the test's clock reaches it,
    // between the frames a game would draw.
    class AllNotesReplay final
    {
      public:
        explicit AllNotesReplay(const PlaySession &session, bool requireAllKinds = true)
            : play_(TaikoMode{}.CreateAutoPlay(session).value())
        {
            const auto &notes = session.Gear().Lanes().front().Notes();
            expectedNoteCount_ = notes.size();
            if (requireAllKinds) Require(notes.size() == 19, "All-notes chart must contain 19 logical notes.");
            std::set<NoteVisualKind> kinds;
            for (const auto &note : notes)
            {
                const auto &view = *session.FindNotePresentation(note.Id());
                kinds.insert(view.visualKind);
                end_ = std::max(end_, view.endTime.value_or(note.Timing()));
            }
            // TickRoll uses the same skin appearance as Roll (also for BigRoll).
            if (requireAllKinds) Require(kinds.size() == 11, "Chart must exercise every Taiko visual kind.");
        }

        [[nodiscard]] RhythmTime End() const
        {
            return end_ + RhythmDuration{500'000};
        }

        NoteProcessResult Advance(PlaySession &session, RhythmTime now)
        {
            NoteProcessResult result;
            const auto steps = play_.log.Steps();
            for (; next_ < steps.size() && StepTime(steps[next_]) <= now; ++next_)
            {
                if (const auto *clock = std::get_if<AttemptClock>(&steps[next_]))
                {
                    result.Append(session.UpdateHolding(clock->time, clock->heldKeys));
                    continue;
                }
                const auto &input = std::get<AttemptInput>(steps[next_]);
                result.Append(session.ProcessInput(input.key, input.edge, input.time));
                if (input.edge == InputEdge::Pressed)
                    held_.Insert(input.key);
                else
                    held_.Erase(input.key);
            }
            result.Append(session.UpdateHolding(now, held_));
            log_.Append(result);
            return result;
        }

        void Verify(const PlaySession &session) const
        {
            Require(session.FinalizedNoteCount() == expectedNoteCount_ && log_.finalizedAccuracies.size() == expectedNoteCount_,
                    "Every logical note must finalize exactly once.");
            for (const auto &note : session.Gear().Lanes().front().Notes())
            {
                Require(note.State() == NoteState::Completed && note.Accuracy().ScoreRate() == 1.0,
                        "The perfect play must complete every note type at 100%.");
                if (note.Accuracy().target.kind != NoteAccuracyKind::Hold)
                    continue;
                const auto &view = *session.FindNotePresentation(note.Id());
                std::size_t index = 0;
                for (const auto &event : log_.events)
                {
                    if (event.noteId != note.Id() || event.type != NoteEventType::TickAccepted)
                        continue;
                    Require(index < view.tickTimes.size() && event.tickIndex == index &&
                                event.eventTime == view.tickTimes[index],
                            "Buzz ticks must appear once in compiled order, at their own time.");
                    ++index;
                }
                Require(index == view.tickTimes.size(), "Every Buzz tick must be taken.");
            }
            std::cout << "Perfect play verified: " << expectedNoteCount_ << " completed; accuracy "
                      << *session.AccuracyRate() * 100 << "%\n";
        }

      private:
        AttemptReplay play_;
        PhysicalKeySet held_;
        std::size_t next_{};
        std::size_t expectedNoteCount_{};
        RhythmTime end_{};
        NoteProcessResult log_;
    };
} // namespace tests

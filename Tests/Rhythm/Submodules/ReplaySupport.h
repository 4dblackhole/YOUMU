#pragma once
#include "Mode/Replay/ReplayCheck.h"
#include "Mode/Replay/ReplayFormat.h"
#include "Mode/Replay/ReplayPlayback.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include "TestSupport.h"
#include <format>
#include <functional>

namespace tests
{
    inline constexpr RhythmDuration ScriptedFrameStep{16'667};

    // Writes `recorded`'s replay, reads it back and plays it on `session`, a new one of the same chart and options.
    // The result must be the same to the last letter, and the play must leave the very same replay again.
    inline void RequireReplayMatches(PlaySession &session, const IPlayResult &recorded, const std::string &name)
    {
        const auto &kept = recorded.Summary().replay;
        Require(kept.has_value(), name + ": the attempt must leave its replay.");
        const auto bytes = EncodeReplay(*kept);
        const auto decoded = DecodeReplay(bytes);
        Require(std::holds_alternative<AttemptReplay>(decoded), name + ": a written replay must read back.");
        const auto &replay = std::get<AttemptReplay>(decoded);
        Require(EncodeReplay(replay) == bytes, name + ": the replay read back must hold every step.");
        const auto run = RunReplay(session, replay, recorded.Summary());
        Require(std::holds_alternative<ReplayRun>(run), name + ": the replay's keys fit the mode.");
        const auto &played = *std::get<ReplayRun>(run).result;
        Require(played.SaveDetail() == recorded.SaveDetail(), name + ": the replay must give the same result detail.");
        Require(played.Summary().score == recorded.Summary().score &&
                    played.Summary().maximumCombo == recorded.Summary().maximumCombo,
                name + ": the replay must give the same score and maximum combo.");
        Require(EncodeReplay(*played.Summary().replay) == bytes, name + ": playing a replay must leave the same one.");
    }

    // Everything a play screen shows of the judged notes, as text: two sessions that look the same give the same one.
    [[nodiscard]] inline std::string JudgedState(const PlaySession &session)
    {
        const auto statistics = session.Statistics();
        std::string state = std::format("score {} combo {}/{} ok {} poor {} sum {}/{}", session.Score(), statistics.combo,
                                        statistics.maximumCombo, statistics.okCount, statistics.poorCount,
                                        statistics.timingErrorSum.count(), statistics.timingErrorCount);
        for (const auto count : statistics.judgements)
            state += std::format(" {}", count);
        for (const auto &lane : session.Gear().Lanes())
            for (const auto &note : lane.Notes())
            {
                const auto progress = note.Progress().value_or(NoteProgress{});
                const auto *presentation = session.FindNotePresentation(note.Id());
                const auto look = presentation ? presentation->VisualNow(note) : NoteVisualKind::Unknown;
                state += std::format(" [{} {}/{} {} {} {}]", static_cast<int>(note.State()), progress.accepted,
                                     progress.required, note.ProcessedTickCount(), note.Accuracy().acceptedTicks,
                                     static_cast<int>(look));
            }
        return state;
    }

    using SessionFactory = std::function<std::unique_ptr<PlaySession>()>;

    // `recorded`'s replay played frame by frame as the play screen does it ends in the recorded state, every time has
    // one state whichever way it is reached, and no step runs before its time.
    inline void RequirePlaybackMatches(const SessionFactory &newSession, const IPlayResult &recorded,
                                       const std::string &name)
    {
        const auto &summary = recorded.Summary();
        auto opened = OpenReplay(*newSession(), *summary.replay, recorded);
        Require(std::holds_alternative<ReplayScript>(opened), name + ": a checked replay must open.");
        const auto script = std::get<ReplayScript>(std::move(opened));
        Require(script.start == summary.initialTime && script.endReason == summary.endReason &&
                    script.controls.size() == summary.controls.size(),
                name + ": the script keeps the attempt's start, ending and marks.");
        const auto session = newSession();
        Require(UseReplayKeys(*session, *summary.replay), name + ": the replay's keys fit a new session.");
        ReplayPlayback playback(script.steps);

        struct Shown
        {
            RhythmTime time;
            std::string state;
            PhysicalKeySet held;
        };
        std::vector<Shown> frames;
        std::size_t played = 0;
        for (auto now = script.start;; now = std::min(now + ScriptedFrameStep, script.end))
        {
            while (playback.Next(*session, now))
                Require(script.steps[played++].playsAt <= now, name + ": no step runs before its time.");
            Require(played == script.steps.size() || script.steps[played].playsAt > now,
                    name + ": every step due by now has run.");
            frames.push_back({now, JudgedState(*session), playback.HeldKeys()});
            if (now == script.end)
                break;
        }
        Require(played == script.steps.size(), name + ": the end comes after the last step.");
        const auto statistics = session->Statistics();
        Require(statistics.maximumCombo == summary.maximumCombo, name + ": the playback ends with the maximum combo.");
        // What Retire counted as missed is no judged step; the replay leaves for the result at that moment.
        const bool retired = std::ranges::any_of(summary.controls, [](const PlayControlEvent &control)
                                                 { return control.type == PlayControlType::Retire; });
        Require(retired || session->Score() == summary.score, name + ": the playback ends with the recorded score.");
        Require(retired || session->Accuracy() == summary.accuracy, name + ": and with the recorded accuracy.");

        const auto requireFrame = [&](const std::size_t at)
        {
            playback.MoveTo(*session, frames[at].time);
            Require(JudgedState(*session) == frames[at].state && playback.HeldKeys() == frames[at].held,
                    std::format("{}: moving to {} us must give the state the playback had there.", name,
                                frames[at].time.count()));
        };
        requireFrame(0);
        requireFrame(frames.size() - 1);
        std::uint64_t seed = 11;
        for (int i = 0; i < 40; ++i)
        {
            seed = seed * 6'364'136'223'846'793'005ULL + 1'442'695'040'888'963'407ULL;
            const auto at = static_cast<std::size_t>((seed >> 33) % frames.size());
            requireFrame(at);
            requireFrame(at); // The same place again changes nothing.
        }
        // Going on from a place the bar went to is the same play.
        requireFrame(frames.size() / 3);
        while (playback.Next(*session, script.end))
        {
        }
        Require(JudgedState(*session) == frames.back().state, name + ": playing on after a move ends the same.");
    }

    // A session with the gauge the game lends it, driven by calls in the order the gameplay controller makes them.
    class ScriptedAttempt final
    {
      public:
        static constexpr RhythmDuration FrameStep = ScriptedFrameStep;
        static constexpr RhythmTime Start{-2'000'000};

        explicit ScriptedAttempt(std::unique_ptr<PlaySession> session)
            : session_(std::move(session)), gauge_(CreateSessionHpGauge(*session_))
        {
            session_->SetHpGauges(std::array{std::ref(*gauge_)});
            session_->SetResultInitialTime(Start);
        }
        [[nodiscard]] PlaySession &Session() noexcept { return *session_; }
        // Frames from `from` up to and including `to`, with the keys held now.
        void Run(const RhythmTime from, const RhythmTime to)
        {
            for (auto now = from; now < to; now += FrameStep)
                static_cast<void>(session_->Update(now, held_));
            static_cast<void>(session_->Update(to, held_));
        }
        void Press(const PhysicalKey key, const RhythmTime at) { Edge(key, InputEdge::Pressed, at); }
        void Release(const PhysicalKey key, const RhythmTime at) { Edge(key, InputEdge::Released, at); }
        void Tap(const PhysicalKey key, const RhythmTime at)
        {
            Press(key, at);
            Release(key, at + RhythmDuration{40'000});
        }
        // The keys the next frames see, without a judged input.
        void SetHeld(std::vector<PhysicalKey> keys) { held_ = std::move(keys); }
        void Pause(const RhythmTime at) { session_->RecordPause(at, true); }
        [[nodiscard]] std::unique_ptr<IPlayResult> End(const PlayEndReason reason, const RhythmTime at,
                                                      const RhythmDuration localOffsetChange = {})
        {
            return session_->TakeResult(reason, at, localOffsetChange);
        }

      private:
        void Edge(const PhysicalKey key, const InputEdge edge, const RhythmTime at)
        {
            static_cast<void>(session_->ProcessInput(key, edge, at));
            std::erase(held_, key);
            if (edge == InputEdge::Pressed)
                held_.push_back(key);
        }
        std::unique_ptr<PlaySession> session_;
        std::unique_ptr<IHpGauge> gauge_; // Lent to session_, which is not used after it.
        std::vector<PhysicalKey> held_;
    };
} // namespace tests

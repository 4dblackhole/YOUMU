#pragma once
#include "Mode/Replay/ReplayCheck.h"
#include "Mode/Replay/ReplayFormat.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include "TestSupport.h"

namespace tests
{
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
        Require(std::holds_alternative<std::unique_ptr<IPlayResult>>(run), name + ": the replay's keys fit the mode.");
        const auto &played = *std::get<std::unique_ptr<IPlayResult>>(run);
        Require(played.SaveDetail() == recorded.SaveDetail(), name + ": the replay must give the same result detail.");
        Require(played.Summary().score == recorded.Summary().score &&
                    played.Summary().maximumCombo == recorded.Summary().maximumCombo,
                name + ": the replay must give the same score and maximum combo.");
        Require(EncodeReplay(*played.Summary().replay) == bytes, name + ": playing a replay must leave the same one.");
    }

    // A session with the gauge the game lends it, driven by calls in the order the gameplay controller makes them.
    class ScriptedAttempt final
    {
      public:
        static constexpr RhythmDuration FrameStep{16'667};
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
        void Control(const PlayControlType type, const RhythmTime from, const RhythmTime to, const bool menu = false)
        {
            session_->RecordControl({type, from, to, 0, menu});
        }
        void Pause(const RhythmTime at) { Control(PlayControlType::Pause, at, at, true); }
        void Rewind(const RhythmTime from, const RhythmTime to)
        {
            session_->RewindJudgements(to);
            Control(PlayControlType::Rewind, from, to);
        }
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

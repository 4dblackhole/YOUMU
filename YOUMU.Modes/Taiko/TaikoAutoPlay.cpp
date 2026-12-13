#include "TaikoAutoPlay.h"
#include "Mode/Submodules/PlaySession.h"
#include <algorithm>
#include <map>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace
{
    // How long a key looks pressed.
    constexpr RhythmDuration KeyDownTime{60'000};
    // A tick takes the keys as they are after the edges of its own microsecond, so a held key goes up one later.
    constexpr RhythmDuration ReleaseDelay{1};

    struct Hit
    {
        NoteAction action{};
    };
    // A hit that stays down until LetGo.
    struct Hold
    {
        NoteAction action{};
    };
    struct LetGo
    {
    };
    // The clock alone reaches this time, with the keys as they are.
    struct ClockPass
    {
    };
    // What a note asks for at one time.
    struct Cue
    {
        RhythmTime time{};
        std::variant<Hit, Hold, LetGo, ClockPass> what;
        // After everything else of its time, whatever note that belongs to.
        bool last{};
    };

    void AddCues(std::vector<Cue> &cues, const PerfectPlay &play)
    {
        for (const auto &hit : play.hits)
            cues.push_back({hit.time, Hit{hit.action}});
        if (!play.heldThrough.empty())
        {
            cues.back().what = Hold{play.hits.back().action};
            for (const auto time : play.heldThrough)
                cues.push_back({time, ClockPass{}});
            cues.push_back({play.heldThrough.back() + ReleaseDelay, LetGo{}});
        }
        if (play.end)
            cues.push_back({*play.end, ClockPass{}, true});
    }

    // Every note's cues in time order. Notes come in lane order and the sort is stable, so cues of one time keep the
    // order of their notes: a Buzz ends before the note on its tail is hit.
    [[nodiscard]] std::vector<Cue> CuesOf(const PlaySession &session)
    {
        std::vector<Cue> cues;
        for (const auto &lane : session.Gear().Lanes())
            for (const auto &note : lane.Notes())
                AddCues(cues, note.PlanPerfectPlay());
        std::ranges::stable_sort(cues, {}, [](const Cue &cue) { return std::pair{cue.time, cue.last}; });
        return cues;
    }

    // Presses and releases the keys and writes them to the log.
    class Hands final
    {
      public:
        explicit Hands(const ModeInputLayout &layout)
        {
            for (const auto &binding : layout.bindings)
            {
                const auto key = std::ranges::find_if(binding.keys, [](const PhysicalKey k) { return k != 0; });
                if (key != binding.keys.end())
                    columns_[binding.action].keys.push_back(*key);
            }
        }
        void Play(const Cue &cue)
        {
            ReleaseUntil(cue.time);
            std::visit([this, time = cue.time](const auto &what) { Do(what, time); }, cue.what);
        }
        // Lets the last keys go and hands the log out.
        [[nodiscard]] AttemptLog Finish() &&
        {
            ReleaseUntil(RhythmTime::max());
            return std::move(log_);
        }

      private:
        struct Columns
        {
            std::vector<PhysicalKey> keys;
            std::size_t next{};
        };
        struct KeyDown
        {
            PhysicalKey key{};
            // None while a held note needs it.
            std::optional<RhythmTime> until;
        };
        struct LastPress
        {
            NoteAction action{};
            RhythmTime time{};
            std::size_t column{};
        };

        void Do(const Hit &hit, const RhythmTime time) { Press(hit.action, time, time + KeyDownTime); }
        void Do(const Hold &hold, const RhythmTime time)
        {
            ReleaseAll(time);
            Press(hold.action, time, std::nullopt);
        }
        void Do(const LetGo &, const RhythmTime time) { ReleaseHeld(time); }
        void Do(const ClockPass &, const RhythmTime time) { log_.Add(AttemptClock{time, held_}); }
        // The action's next column, or the one after it when another action just took that side at the same time.
        [[nodiscard]] std::size_t ColumnFor(const NoteAction action, const Columns &columns, const RhythmTime time) const
        {
            const bool together = last_ && last_->time == time && last_->action != action;
            const bool sameSide = together && last_->column == columns.next;
            return sameSide ? (columns.next + 1) % columns.keys.size() : columns.next;
        }
        void Press(const NoteAction action, const RhythmTime time, const std::optional<RhythmTime> until)
        {
            const auto found = columns_.find(action);
            if (found == columns_.end())
                return;
            auto &columns = found->second;
            const auto column = ColumnFor(action, columns, time);
            const auto key = columns.keys[column];
            columns.next = (column + 1) % columns.keys.size();
            last_ = LastPress{action, time, column};
            if (held_.Contains(key))
                Release(key, time);
            log_.Add(AttemptInput{time, key, InputEdge::Pressed});
            held_.Insert(key);
            down_.push_back({key, until});
        }
        void Release(const PhysicalKey key, const RhythmTime time)
        {
            log_.Add(AttemptInput{time, key, InputEdge::Released});
            held_.Erase(key);
            std::erase_if(down_, [key](const KeyDown &down) { return down.key == key; });
        }
        // Every tap is down equally long, so down_ is in the order the taps end.
        void ReleaseUntil(const RhythmTime time)
        {
            const auto due = [time](const KeyDown &down) { return down.until && *down.until <= time; };
            for (auto next = std::ranges::find_if(down_, due); next != down_.end(); next = std::ranges::find_if(down_, due))
                Release(next->key, *next->until);
        }
        void ReleaseAll(const RhythmTime time)
        {
            while (!down_.empty())
                Release(down_.front().key, time);
        }
        void ReleaseHeld(const RhythmTime time)
        {
            const auto held = std::ranges::find_if(down_, [](const KeyDown &down) { return !down.until; });
            if (held != down_.end())
                Release(held->key, time);
        }

        std::map<NoteAction, Columns> columns_;
        std::vector<KeyDown> down_;
        PhysicalKeySet held_;
        std::optional<LastPress> last_;
        AttemptLog log_;
    };
} // namespace

AttemptReplay BuildTaikoAutoPlay(const PlaySession &session, const ModeInputLayout &layout)
{
    Hands hands(layout);
    for (const auto &cue : CuesOf(session))
        hands.Play(cue);
    return {std::move(hands).Finish(), KeysOf(layout), {}};
}

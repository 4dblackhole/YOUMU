#include "Model/Submodules/LongNotePairing.h"
#include <algorithm>
#include <deque>
#include <map>

namespace
{
    // Pairs each tail with the earliest open head of its key type; what is left over stays Unmatched.
    void PairInAuthoredOrder(std::span<const LongNoteMark> lane, std::vector<LongNoteRole> &roles)
    {
        // Heads waiting for a tail, per key type, oldest first.
        std::map<int, std::deque<std::size_t>> open;
        for (std::size_t i = 0; i < lane.size(); ++i)
        {
            const auto &mark = lane[i];
            if (mark.endpoint == LongNoteEndpoint::None)
                continue;
            roles[i].fate = LongNoteFate::Unmatched;
            if (mark.endpoint == LongNoteEndpoint::Head)
            {
                open[mark.keyType].push_back(i);
                continue;
            }
            const auto waiting = open.find(mark.keyType);
            if (waiting == open.end() || waiting->second.empty())
                continue;
            const auto head = waiting->second.front();
            waiting->second.pop_front();
            roles[head].partner = i;
            roles[i].partner = head;
        }
    }

    void SetPairFate(std::vector<LongNoteRole> &roles, const std::size_t head, const LongNoteFate fate)
    {
        roles[head].fate = fate;
        if (const auto tail = roles[head].partner)
            roles[*tail].fate = fate;
    }
} // namespace

std::vector<LongNoteRole> ResolveLongNotes(const std::span<const LongNoteMark> lane,
                                          const LongNoteComputable &computable)
{
    std::vector<LongNoteRole> roles(lane.size());
    PairInAuthoredOrder(lane, roles);

    std::vector<std::size_t> heads;
    for (std::size_t i = 0; i < lane.size(); ++i)
        if (lane[i].endpoint == LongNoteEndpoint::Head)
            heads.push_back(i);
    // Time order; the stable sort keeps authored order between heads at the same time.
    std::ranges::stable_sort(heads, {}, [lane](const std::size_t head) { return lane[head].timing; });

    // The end of the last kept long note; RhythmTime::max() once a head without a tail holds the lane.
    std::optional<RhythmTime> heldUntil;
    for (const auto head : heads)
    {
        const auto tail = roles[head].partner;
        const auto begin = lane[head].timing;
        if (tail && lane[*tail].timing < begin)
            SetPairFate(roles, head, LongNoteFate::Reversed);
        else if (tail && computable && !computable(head, *tail))
            SetPairFate(roles, head, LongNoteFate::Uncomputable);
        else if (heldUntil && begin <= *heldUntil)
            SetPairFate(roles, head, LongNoteFate::Overlapped);
        else if (tail)
        {
            SetPairFate(roles, head, LongNoteFate::Played);
            heldUntil = lane[*tail].timing;
        }
        else
            heldUntil = RhythmTime::max();
    }
    return roles;
}

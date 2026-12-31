#pragma once
#include "Note/Submodules/INoteRule.h"
#include <algorithm>
#include <array>
#include <string_view>
#include <utility>
#include <vector>

[[nodiscard]] inline NoteEvent MakeEvent(const NoteRuleContext &context,
                                         const NoteEventType type, const NoteState before,
                                         const NoteState after, const JudgementResult judgement,
                                         const RhythmTime eventTime,
                                         const std::size_t hitIndex = 0,
                                         const std::size_t tickIndex = 0) noexcept
{
    return NoteEvent{context.noteId, type,      before,   after,
                     judgement,      eventTime, hitIndex, tickIndex};
}

// A hit of a note that takes several: HitAccepted, then what the note became with it.
inline void PushAcceptedHit(const NoteRuleContext &context, NoteProcessResult &output, const NoteState before,
                            const NoteState after, const JudgementResult &judgement, const RhythmTime eventTime,
                            const std::size_t hitIndex)
{
    const NoteEventType stage = after == NoteState::Completed ? NoteEventType::Completed : NoteEventType::StageAdvanced;
    output.events.push_back(
        MakeEvent(context, NoteEventType::HitAccepted, before, after, judgement, eventTime, hitIndex));
    output.events.push_back(MakeEvent(context, stage, before, after, judgement, eventTime, hitIndex));
}

[[nodiscard]] inline JudgementResult MissJudgement(const NoteRuleContext &context,
                                                   const RhythmTime time) noexcept
{
    return {JudgementGrade::Miss, time - context.noteTime, 0.0};
}

// Rules keep their tick times in chronological order, sorted once when the rule is built.
[[nodiscard]] inline std::vector<RhythmTime> SortedTimes(std::vector<RhythmTime> times)
{
    std::ranges::sort(times);
    return times;
}

[[nodiscard]] inline bool IsTerminal(const NoteState state) noexcept
{
    return state == NoteState::Completed || state == NoteState::Missed;
}

inline void MarkRuleMissed(const NoteRuleContext &context, const RhythmTime time,
                           NoteState &state, NoteProcessResult &output,
                           std::size_t hitIndex = 0, std::size_t tickIndex = 0)
{
    if (IsTerminal(state))
        return;
    const NoteState before = state;
    state = NoteState::Missed;
    output.events.push_back(MakeEvent(context, NoteEventType::Missed, before, state,
                                      MissJudgement(context, time), time, hitIndex, tickIndex));
}

#if defined(_DEBUG)
[[nodiscard]] inline std::wstring_view StateName(const NoteState state) noexcept
{
    constexpr std::array<std::pair<NoteState, std::wstring_view>, 6> Names{{
        {NoteState::Pending, L"Pending"},
        {NoteState::Active, L"Active"},
        {NoteState::AwaitingAdditionalInput, L"Awaiting input"},
        {NoteState::Holding, L"Holding"},
        {NoteState::Completed, L"Completed"},
        {NoteState::Missed, L"Missed"},
    }};
    const auto found = std::ranges::find(Names, state, &std::pair<NoteState, std::wstring_view>::first);
    return found == Names.end() ? L"Unknown" : found->second;
}
#endif
